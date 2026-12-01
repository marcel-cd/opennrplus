// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import { eq, isNotNull, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { longRdIdHex } from '../gateways/long-rd-id.js';
import { NetworkService } from '../gateways/network.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { decodeJoinRequest, encodeJoinResponse, type JoinResponse } from './cbor-shapes.js';
import { reserveCloudSsn } from './cloud-ssn.js';
import { JrcStore, LongRdIdExhausted } from './jrc.store.js';
import { JrcMgmtService } from './jrc-mgmt.service.js';
import {
  decodeReplayBitmap,
  decrypt0,
  deriveCloudContext,
  encrypt0,
  type OscoreContext,
  peekRequestKid,
  type ReplayState,
  type RequestMeta,
} from './oscore-codec.js';

/**
 * RFC 9031 CoJP claim state machine, the cloud side of the join. One
 * network, so there is no cross-tenant check: any registered node that
 * joins through any enrolled gateway waits for the operator.
 *
 * Entry points:
 *   - `handleJoinRequest` — from the MQTT ingress for `tb/+/dev/+/cojp`:
 *     decrypt, run the machine, return the encrypted Join_Response.
 *   - `listPending` / `approveClaim` / `rejectClaim` — the operator REST
 *     surface. They only flip flags; the node polls and reads the result.
 */
@Injectable()
export class JrcService implements OnModuleInit {
  private readonly log = new Logger('Jrc');

  // Poll interval for a pending node (architecture doc: 30 s).
  private static readonly PENDING_RETRY_S = 30;
  /** C1: a joined node's status report period until the network configuration (2.4) carries it. */
  private static readonly REPORT_INTERVAL_S = 300;

  private readonly store: JrcStore;

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(JrcMgmtService) private readonly mgmt: JrcMgmtService,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {
    this.store = new JrcStore(db);
  }

  onModuleInit(): void {
    this.mgmt.setClosedListener(() => this.publishNetworkRoster());
  }

  /**
   * Decrypt, evaluate, encrypt. Returns the wire bytes for `cojp_cmd`, or
   * null to drop silently (unknown kid, replay, bad shape).
   */
  async handleJoinRequest(args: {
    gatewayCode: string;
    eui64: Uint8Array;
    oscoreBytes: Uint8Array;
  }): Promise<{ oscoreResponse: Uint8Array } | null> {
    const { gatewayCode, eui64: topicEui64, oscoreBytes } = args;

    // Look the node up by its OSCORE kid, not the topic EUI: a pledge talks
    // from a provisional address, so the topic EUI may be a pseudo-EUI. The
    // kid is bound to the identity EUI through PSK_JRC; the topic EUI only
    // routes the reply.
    const peek = peekRequestKid(oscoreBytes);
    if (!peek.ok) {
      const head = bytesToHex(oscoreBytes.subarray(0, 16));
      this.log.warn(
        `cojp from gw=${gatewayCode} eui=${bytesToHex(topicEui64)}: ${peek.reason}` +
          ` — wire ${oscoreBytes.length}B, head=${head}`,
      );
      return null;
    }
    const row = await this.store.readByOscoreKid(peek.kid);
    if (!row?.pskJrc) {
      this.log.warn(
        `cojp from unknown kid=${bytesToHex(peek.kid)} (topic eui=${bytesToHex(topicEui64)}) on gw=${gatewayCode}`,
      );
      return null;
    }
    if (!bytesEqual(row.eui64, topicEui64)) {
      this.log.debug(
        `cojp: identity eui=${bytesToHex(row.eui64)} differs from topic eui=${bytesToHex(topicEui64)}`,
      );
    }

    const ctx = deriveCloudContext(row.pskJrc, row.eui64);
    let plaintext: Uint8Array;
    let newReplay: ReplayState;
    let requestMeta: RequestMeta;
    try {
      const replay: ReplayState = {
        highWater: row.oscoreReplayHighWater,
        bitmap: decodeReplayBitmap(row.oscoreReplayBitmap),
      };
      const r = decrypt0(ctx, oscoreBytes, replay);
      plaintext = r.plaintext;
      newReplay = r.newReplay;
      requestMeta = r.request;
    } catch (err) {
      // Tag failure or replay: drop and log.
      this.log.warn(
        `cojp decrypt failed for eui64=${bytesToHex(row.eui64)}: ${(err as Error).message}`,
      );
      return null;
    }
    // A Join_Request means the node is a pledge again: a queued UNPROVISION
    // has nothing left to do.
    this.mgmt.onJoinRequest(row.serial);

    let req: ReturnType<typeof decodeJoinRequest>;
    try {
      req = decodeJoinRequest(plaintext);
    } catch (err) {
      this.log.warn(
        `cojp bad JoinRequest from eui64=${bytesToHex(row.eui64)}: ${(err as Error).message} ` +
          `(plaintext ${plaintext.length}B = ${bytesToHex(plaintext)})`,
      );
      return null;
    }
    if (req.firmwareVersion || req.retryCount != null) {
      this.log.debug(
        `cojp fw=${req.firmwareVersion ?? '?'} retry=${req.retryCount ?? 0} eui=${bytesToHex(row.eui64)}`,
      );
    }

    if (!(await this.store.gatewayKnown(gatewayCode))) {
      this.log.warn(`cojp via unknown gateway code=${gatewayCode}`);
      return this.encryptAndPersist(
        row.serial,
        ctx,
        { status: 'unknown_eui64', reason: 'gateway unknown' },
        requestMeta,
        newReplay,
      );
    }

    const response = await this.runStateMachine(row, gatewayCode, newReplay);
    return this.encryptAndPersist(row.serial, ctx, response, requestMeta, newReplay);
  }

  /** Encrypt under a freshly reserved cloud SSN and persist the replay window. */
  private async encryptAndPersist(
    serial: string,
    ctx: OscoreContext,
    response: JoinResponse,
    requestMeta: RequestMeta,
    replay: ReplayState,
  ): Promise<{ oscoreResponse: Uint8Array }> {
    const responseBytes = encodeJoinResponse(response);
    ctx.senderSequenceNumber = await reserveCloudSsn(this.db, serial);
    const oscoreResponse = encrypt0(ctx, responseBytes, requestMeta);
    await this.store.persistReplay(serial, replay);
    return { oscoreResponse };
  }

  private async runStateMachine(
    row: NodeRegistryRow,
    gatewayCode: string,
    replay: ReplayState,
  ): Promise<JoinResponse> {
    if (row.claimState === 'blocked') {
      await this.store.persistReplay(row.serial, replay);
      return { status: 'blocked', reason: row.blockedReason ?? 'operator blocked this claim' };
    }

    if (row.claimState === 'unclaimed') {
      await this.store.persistAfterCheck(row.serial, replay, { claimState: 'pending_admin' });
      this.log.log(
        `cojp claim opened: serial=${row.serial} via ${gatewayCode} (awaiting operator)`,
      );
      this.claimsChanged();
      return { status: 'pending', retryAfterS: JrcService.PENDING_RETRY_S };
    }

    if (row.claimState === 'pending_admin' && !row.adminApproved) {
      await this.store.persistReplay(row.serial, replay);
      return { status: 'pending', retryAfterS: JrcService.PENDING_RETRY_S };
    }

    // Approved, or committed and re-polling (lost response): same answer.
    if (row.claimState === 'pending_admin' || row.claimState === 'committed') {
      return this.finaliseCommit(row, gatewayCode, replay);
    }

    throw new Error(`unexpected claim_state: ${row.claimState}`);
  }

  /**
   * Commit and build the JoinResponseOk. Every part is idempotent: a node
   * re-polls after a lost response and must get the same keys and address.
   * Then publish the EUI → serial mapping so the gateway can address it.
   */
  private async finaliseCommit(
    row: NodeRegistryRow,
    gatewayCode: string,
    replay: ReplayState,
  ): Promise<JoinResponse> {
    const keys = await this.network.getOrAllocate();

    const wasFirstCommit = row.claimState !== 'committed';
    let longRdId: number;
    try {
      longRdId = await this.store.commitState(row, replay, wasFirstCommit);
    } catch (err) {
      if (!(err instanceof LongRdIdExhausted)) throw err;
      await this.store.persistReplay(row.serial, replay);
      this.log.error(`cojp commit refused: no Long RD ID left (serial=${row.serial})`);
      return { status: 'blocked', reason: 'no Long RD ID left in this network' };
    }
    if (wasFirstCommit) {
      this.log.log(`cojp committed: serial=${row.serial} short=${longRdIdHex(longRdId)}`);
      this.claimsChanged();
      this.realtime.publishCacheInvalidate(['devices']);
    }

    // On every commit-path call, so the retained roster heals a failed publish.
    await this.publishRoster(gatewayCode, row.eui64, row.serial);

    // The OpenNR+ parameters (doc/cloud/cojp.md): the network's MAC
    // security keys and Network ID — the ones the gateway got at its enrol
    // — and this node's Long RD ID. The registry's address counter gives
    // Long RD IDs (0x0001..0xEFFF, never reused); the gateways draw theirs
    // from the same counter, so they are unique in the network.
    return {
      status: 'ok',
      macIntegrityKey: keys.macIntegrityKey,
      macCipherKey: keys.macCipherKey,
      networkId: keys.networkId,
      longRdId: longRdId,
      issuedAt: Math.floor(Date.now() / 1000),
      cfg: { reportIntervalS: JrcService.REPORT_INTERVAL_S },
    };
  }

  /** The per-join hint plus the current roster; best-effort (the node has its keys). */
  private async publishRoster(
    gatewayCode: string,
    eui64: Uint8Array | Buffer,
    serial: string,
  ): Promise<void> {
    const joinedAt = new Date();
    try {
      await this.publisher.publishDeviceJoined(gatewayCode, {
        eui64Hex: bytesToHex(eui64),
        serial,
        joinedAt,
      });
    } catch (err) {
      this.log.warn(`publishDeviceJoined failed: ${(err as Error).message}`);
    }
    try {
      await this.sendRoster(gatewayCode, await this.store.rosterDevices(), joinedAt);
    } catch (err) {
      this.log.warn(`publishDevicesRoster failed: ${(err as Error).message}`);
    }
  }

  /** Re-publish the roster to every gateway, e.g. after a release. Best-effort per gateway. */
  async publishNetworkRoster(): Promise<void> {
    const generatedAt = new Date();
    try {
      const [all, roster] = await Promise.all([
        this.db.select({ code: gateways.code }).from(gateways).where(isNotNull(gateways.code)),
        this.store.rosterDevices(),
      ]);
      for (const g of all) {
        try {
          await this.sendRoster(g.code, roster, generatedAt);
        } catch (err) {
          this.log.warn(`publishDevicesRoster ${g.code} failed: ${(err as Error).message}`);
        }
      }
    } catch (err) {
      this.log.warn(`roster republish failed: ${(err as Error).message}`);
    }
  }

  private async sendRoster(
    gatewayCode: string,
    roster: Awaited<ReturnType<JrcStore['rosterDevices']>>,
    generatedAt: Date,
  ): Promise<void> {
    const net = await this.network.ensureRow();
    return this.publisher.publishDevicesRoster(gatewayCode, {
      networkId: net.id,
      generatedAt,
      devices: roster.map((r) => ({
        eui64Hex: bytesToHex(r.eui64),
        serial: r.serial,
        hwModel: r.hwModel ?? undefined,
        longRdId: r.longRdId ?? undefined,
      })),
    });
  }

  // ── Operator REST surface ─────────────────────────────────────────

  /** Claims needing the operator: `pending_admin` (approve / reject) and `blocked`. */
  async listPending(): Promise<NodeRegistryRow[]> {
    return this.db
      .select()
      .from(nodeRegistry)
      .where(sql`${nodeRegistry.claimState} IN ('pending_admin','blocked')`)
      .orderBy(sql`${nodeRegistry.claimStateChangedAt} DESC`);
  }

  /** Sets `admin_approved`; the node's next Join_Request commits. */
  async approveClaim(
    eui64: Uint8Array,
  ): Promise<
    { ok: true; row: NodeRegistryRow } | { ok: false; reason: 'not_found' | 'wrong_state' }
  > {
    const row = await this.store.readByEui64(eui64);
    if (!row) return { ok: false, reason: 'not_found' };
    if (row.claimState !== 'pending_admin') return { ok: false, reason: 'wrong_state' };
    await this.db
      .update(nodeRegistry)
      .set({ adminApproved: true, updatedAt: new Date() })
      .where(eq(nodeRegistry.serial, row.serial));
    this.claimsChanged();
    return { ok: true, row: { ...row, adminApproved: true } };
  }

  /** Blocks the claim with the operator's reason; the next poll gets `blocked`. */
  async rejectClaim(
    eui64: Uint8Array,
    reason: string,
  ): Promise<{ ok: true; row: NodeRegistryRow } | { ok: false; reason: 'not_found' }> {
    const row = await this.store.readByEui64(eui64);
    if (!row) return { ok: false, reason: 'not_found' };
    await this.db
      .update(nodeRegistry)
      .set({
        claimState: 'blocked',
        claimStateChangedAt: new Date(),
        blockedReason: reason,
        updatedAt: new Date(),
      })
      .where(eq(nodeRegistry.serial, row.serial));
    this.claimsChanged();
    return { ok: true, row: { ...row, claimState: 'blocked', blockedReason: reason } };
  }

  /** A claim state changed: the operator's lists of joins and registered nodes. */
  private claimsChanged(): void {
    this.realtime.publishCacheInvalidate(['pending-claims']);
    this.realtime.publishCacheInvalidate(['registered-nodes']);
  }
}

function bytesToHex(b: Uint8Array | Buffer): string {
  return Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
}

function bytesEqual(a: Uint8Array | Buffer, b: Uint8Array | Buffer): boolean {
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}

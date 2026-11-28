// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import { and, eq, isNotNull, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeMgmtCommands } from '../db/schema/node-mgmt.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { NetworkService } from '../gateways/network.service.js';
import { allocateShortAddr, shortAddrHex } from '../gateways/short-addr.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { decodeJoinRequest, encodeJoinResponse, type JoinResponse } from './cbor-shapes.js';
import { reserveCloudSsn } from './cloud-ssn.js';
import { JrcMgmtService } from './jrc-mgmt.service.js';
import {
  decodeReplayBitmap,
  decrypt0,
  deriveCloudContext,
  encodeReplayBitmap,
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

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(JrcMgmtService) private readonly mgmt: JrcMgmtService,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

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
    const row = await this.readByOscoreKid(peek.kid);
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

    if (!(await this.gatewayKnown(gatewayCode))) {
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
    await this.persistReplay(serial, replay);
    return { oscoreResponse };
  }

  private async runStateMachine(
    row: NodeRegistryRow,
    gatewayCode: string,
    replay: ReplayState,
  ): Promise<JoinResponse> {
    if (row.claimState === 'blocked') {
      await this.persistReplay(row.serial, replay);
      return { status: 'blocked', reason: row.blockedReason ?? 'operator blocked this claim' };
    }

    if (row.claimState === 'unclaimed') {
      await this.persistAfterCheck(row.serial, replay, { claimState: 'pending_admin' });
      this.log.log(
        `cojp claim opened: serial=${row.serial} via ${gatewayCode} (awaiting operator)`,
      );
      this.realtime.publishCacheInvalidate(['pending-claims']);
      return { status: 'pending', retryAfterS: JrcService.PENDING_RETRY_S };
    }

    if (row.claimState === 'pending_admin' && !row.adminApproved) {
      await this.persistReplay(row.serial, replay);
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
    let shortAddr: number;
    try {
      shortAddr = await this.commitState(row, replay, wasFirstCommit);
    } catch (err) {
      if (!(err instanceof ShortAddrExhausted)) throw err;
      await this.persistReplay(row.serial, replay);
      this.log.error(`cojp commit refused: no short address left (serial=${row.serial})`);
      return { status: 'blocked', reason: 'no short address left in this network' };
    }
    if (wasFirstCommit) {
      this.log.log(`cojp committed: serial=${row.serial} short=${shortAddrHex(shortAddr)}`);
      this.realtime.publishCacheInvalidate(['pending-claims']);
      this.realtime.publishCacheInvalidate(['devices']);
    }

    // On every commit-path call, so the retained roster heals a failed publish.
    await this.publishRoster(gatewayCode, row.eui64, row.serial);

    // TODO(3.2): OpenNR+ parameters (MAC security keys -4 5.9, Long RD ID,
    // network ID, C1 configuration) replace the interim k1 / k2 / pan /
    // fleet / short address. Key 7 (tenant_id) carries the network id.
    return {
      status: 'ok',
      k1: keys.fleetK1Key,
      k2: keys.fleetK2Key,
      panId: keys.fleetPan,
      fleetId: keys.fleetId,
      serial: row.serial,
      tenantId: uuidToBytes(keys.networkId),
      issuedAt: Math.floor(Date.now() / 1000),
      // 0 = never.
      expiresAt: 0,
      shortAddr,
    };
  }

  /**
   * One transaction: flip to committed (on the first commit only), give the
   * node its short address (kept on re-polls), persist the replay window,
   * upsert the `devices` row. Throws `ShortAddrExhausted` (nothing written)
   * when the counter is used up.
   */
  private async commitState(
    row: NodeRegistryRow,
    replay: ReplayState,
    transitionToCommitted: boolean,
  ): Promise<number> {
    return this.db.transaction(async (tx) => {
      const set: Partial<typeof nodeRegistry.$inferInsert> = {
        oscoreReplayHighWater: replay.highWater,
        oscoreReplayBitmap: encodeReplayBitmap(replay.bitmap),
        updatedAt: new Date(),
      };
      if (transitionToCommitted) {
        set.claimState = 'committed';
        set.claimStateChangedAt = new Date();
      }
      // Locked, so two concurrent polls can't both allocate.
      const [current] = await tx
        .select({ shortAddr: nodeRegistry.shortAddr })
        .from(nodeRegistry)
        .where(eq(nodeRegistry.serial, row.serial))
        .for('update');
      let shortAddr = current?.shortAddr ?? null;
      if (shortAddr == null) {
        shortAddr = await allocateShortAddr(tx);
        if (shortAddr == null) throw new ShortAddrExhausted();
        set.shortAddr = shortAddr;
      }
      await tx.update(nodeRegistry).set(set).where(eq(nodeRegistry.serial, row.serial));
      await tx
        .insert(devices)
        .values({ code: row.serial, hwModel: row.hwModel })
        .onConflictDoUpdate({
          target: devices.code,
          // A released node coming back revives its row, history included.
          set: { hwModel: row.hwModel, releasedAt: null, updatedAt: new Date() },
        });
      return shortAddr;
    });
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
      await this.sendRoster(gatewayCode, await this.rosterDevices(), joinedAt);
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
        this.rosterDevices(),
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

  /**
   * Every committed node, plus every released node whose UNPROVISION is
   * still open: it keeps its retired address until it wipes, and the
   * gateway can only reach it (and attribute its answer) through that.
   */
  private async rosterDevices() {
    const cols = {
      eui64: nodeRegistry.eui64,
      serial: nodeRegistry.serial,
      hwModel: nodeRegistry.hwModel,
    };
    const [committed, releasing] = await Promise.all([
      this.db
        .select({ ...cols, shortAddr: nodeRegistry.shortAddr })
        .from(nodeRegistry)
        .where(eq(nodeRegistry.claimState, 'committed')),
      this.db
        .select({ ...cols, shortAddr: nodeMgmtCommands.shortAddr })
        .from(nodeMgmtCommands)
        .innerJoin(nodeRegistry, eq(nodeRegistry.serial, nodeMgmtCommands.serial))
        .where(and(eq(nodeMgmtCommands.status, 'pending'), isNotNull(nodeMgmtCommands.shortAddr))),
    ]);
    const live = new Set(committed.map((r) => r.serial));
    return [...committed, ...releasing.filter((r) => !live.has(r.serial))];
  }

  private async sendRoster(
    gatewayCode: string,
    roster: Awaited<ReturnType<JrcService['rosterDevices']>>,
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
        shortAddr: r.shortAddr ?? undefined,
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
    const row = await this.readByEui64(eui64);
    if (!row) return { ok: false, reason: 'not_found' };
    if (row.claimState !== 'pending_admin') return { ok: false, reason: 'wrong_state' };
    await this.db
      .update(nodeRegistry)
      .set({ adminApproved: true, updatedAt: new Date() })
      .where(eq(nodeRegistry.serial, row.serial));
    this.realtime.publishCacheInvalidate(['pending-claims']);
    return { ok: true, row: { ...row, adminApproved: true } };
  }

  /** Blocks the claim with the operator's reason; the next poll gets `blocked`. */
  async rejectClaim(
    eui64: Uint8Array,
    reason: string,
  ): Promise<{ ok: true; row: NodeRegistryRow } | { ok: false; reason: 'not_found' }> {
    const row = await this.readByEui64(eui64);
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
    this.realtime.publishCacheInvalidate(['pending-claims']);
    return { ok: true, row: { ...row, claimState: 'blocked', blockedReason: reason } };
  }

  // ── Persistence ───────────────────────────────────────────────────

  private async readByEui64(eui64: Uint8Array): Promise<NodeRegistryRow | null> {
    const [row] = await this.db
      .select()
      .from(nodeRegistry)
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64)))
      .limit(1);
    return row ?? null;
  }

  /**
   * By OSCORE kid = low 7 bytes of the identity EUI-64 (wire contract).
   * Collision-free in practice: 56 bits, colliding only across OUIs.
   */
  private async readByOscoreKid(kid: Uint8Array): Promise<NodeRegistryRow | null> {
    const [row] = await this.db
      .select()
      .from(nodeRegistry)
      .where(sql`substring(${nodeRegistry.eui64} from 2 for 7) = ${Buffer.from(kid)}`)
      .limit(1);
    return row ?? null;
  }

  private async gatewayKnown(gatewayCode: string): Promise<boolean> {
    const [g] = await this.db
      .select({ id: gateways.id })
      .from(gateways)
      .where(eq(gateways.code, gatewayCode))
      .limit(1);
    return !!g;
  }

  /** Replay-window advance only (the usual repeat poll). */
  private async persistReplay(serial: string, replay: ReplayState): Promise<void> {
    await this.persistAfterCheck(serial, replay, {});
  }

  /** Replay-window advance plus a state change, in one UPDATE. */
  private async persistAfterCheck(
    serial: string,
    replay: ReplayState,
    patch: { claimState?: NodeRegistryRow['claimState']; blockedReason?: string | null },
  ): Promise<void> {
    const set: Partial<typeof nodeRegistry.$inferInsert> = {
      oscoreReplayHighWater: replay.highWater,
      oscoreReplayBitmap: encodeReplayBitmap(replay.bitmap),
      updatedAt: new Date(),
    };
    if (patch.claimState !== undefined) {
      set.claimState = patch.claimState;
      set.claimStateChangedAt = new Date();
    }
    if (patch.blockedReason !== undefined) set.blockedReason = patch.blockedReason;
    await this.db.update(nodeRegistry).set(set).where(eq(nodeRegistry.serial, serial));
  }
}

/** The network's short-address counter is used up; the join is refused. */
class ShortAddrExhausted extends Error {}

function bytesToHex(b: Uint8Array | Buffer): string {
  return Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
}

function bytesEqual(a: Uint8Array | Buffer, b: Uint8Array | Buffer): boolean {
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}

/** Postgres UUID string → 16 raw bytes, for JoinResponseOk key 7. */
function uuidToBytes(uuid: string): Uint8Array {
  const hex = uuid.replace(/-/g, '');
  if (hex.length !== 32) throw new Error(`bad uuid: ${uuid}`);
  const out = new Uint8Array(16);
  for (let i = 0; i < 16; i++) {
    out[i] = Number.parseInt(hex.slice(i * 2, i * 2 + 2), 16);
  }
  return out;
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes, randomInt } from 'node:crypto';
import type { GatewayAuditEvent } from '@opennrplus/shared';
import {
  Inject,
  Injectable,
  Logger,
  type OnModuleDestroy,
  type OnModuleInit,
} from '@nestjs/common';
import { encode as cborEncode } from 'cbor2';
import { and, eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.token.js';
import { NODE_MGMT_UNPROVISION, nodeMgmtCommands } from '../db/schema/node-mgmt.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { reserveCloudSsn } from './cloud-ssn.js';
import { JrcPublisherService } from './jrc-publisher.service.js';
import {
  decryptResponse,
  deriveCloudContext,
  encryptRequest,
  type MgmtResponse,
  type OscoreContext,
  peekCoapHeader,
} from './oscore-codec.js';

/** A management command that hasn't been answered yet. */
export interface OpenCommand {
  id: string;
  serial: string;
  eui64: Uint8Array;
  type: number;
  reason: string | null;
  attempts: number;
  lastSentAt: Date | null;
  /** Rounds that ended without an answer since boot; drives the back-off. */
  failedRounds: number;
}

/** Persistence seam: the DB in production, an in-memory fake in the spec. */
export interface NodeMgmtStore {
  loadOpen(): Promise<OpenCommand[]>;
  /** Insert a pending command, or return the one already pending for the serial. */
  insertPending(cmd: {
    serial: string;
    eui64: Uint8Array;
    type: number;
    reason: string | null;
    shortAddr: number | null;
    createdByUserId: string;
  }): Promise<OpenCommand>;
  pskJrc(serial: string): Promise<Uint8Array | null>;
  reserveSsn(serial: string): Promise<number>;
  markSent(id: string, at: Date): Promise<void>;
  finish(id: string, status: 'acked' | 'rejected', resultCode: number | null): Promise<void>;
}

export const NODE_MGMT_STORE = Symbol('NODE_MGMT_STORE');

@Injectable()
export class DbNodeMgmtStore implements NodeMgmtStore {
  constructor(@Inject(DB) private readonly db: Db) {}

  async loadOpen(): Promise<OpenCommand[]> {
    const rows = await this.db
      .select({
        id: nodeMgmtCommands.id,
        serial: nodeMgmtCommands.serial,
        eui64: nodeRegistry.eui64,
        type: nodeMgmtCommands.type,
        reason: nodeMgmtCommands.reason,
        attempts: nodeMgmtCommands.attempts,
        lastSentAt: nodeMgmtCommands.lastSentAt,
      })
      .from(nodeMgmtCommands)
      .innerJoin(nodeRegistry, eq(nodeRegistry.serial, nodeMgmtCommands.serial))
      .where(eq(nodeMgmtCommands.status, 'pending'));
    return rows.map((r) => ({ ...r, eui64: new Uint8Array(r.eui64), failedRounds: 0 }));
  }

  async insertPending(cmd: Parameters<NodeMgmtStore['insertPending']>[0]): Promise<OpenCommand> {
    const [inserted] = await this.db
      .insert(nodeMgmtCommands)
      .values({
        serial: cmd.serial,
        type: cmd.type,
        reason: cmd.reason,
        shortAddr: cmd.shortAddr,
        createdByUserId: cmd.createdByUserId,
      })
      .onConflictDoNothing()
      .returning();
    const row =
      inserted ??
      (
        await this.db
          .select()
          .from(nodeMgmtCommands)
          .where(
            and(eq(nodeMgmtCommands.serial, cmd.serial), eq(nodeMgmtCommands.status, 'pending')),
          )
          .limit(1)
      )[0];
    if (!row) throw new Error(`could not queue management command for ${cmd.serial}`);
    return {
      id: row.id,
      serial: row.serial,
      eui64: cmd.eui64,
      type: row.type,
      reason: row.reason,
      attempts: row.attempts,
      lastSentAt: row.lastSentAt,
      failedRounds: 0,
    };
  }

  async pskJrc(serial: string): Promise<Uint8Array | null> {
    const [row] = await this.db
      .select({ pskJrc: nodeRegistry.pskJrc })
      .from(nodeRegistry)
      .where(eq(nodeRegistry.serial, serial))
      .limit(1);
    return row?.pskJrc ? new Uint8Array(row.pskJrc) : null;
  }

  reserveSsn(serial: string): Promise<number> {
    return reserveCloudSsn(this.db, serial);
  }

  async markSent(id: string, at: Date): Promise<void> {
    await this.db
      .update(nodeMgmtCommands)
      .set({ attempts: sql`${nodeMgmtCommands.attempts} + 1`, lastSentAt: at })
      .where(eq(nodeMgmtCommands.id, id));
  }

  async finish(id: string, status: 'acked' | 'rejected', resultCode: number | null): Promise<void> {
    await this.db
      .update(nodeMgmtCommands)
      .set({ status, resultCode, completedAt: new Date() })
      .where(and(eq(nodeMgmtCommands.id, id), eq(nodeMgmtCommands.status, 'pending')));
  }
}

interface InFlight {
  cmd: OpenCommand;
  eui: string;
  gatewayCode: string;
  ctx: OscoreContext;
  pivBytes: Uint8Array;
  /** Tries left in this round, this one included. */
  triesLeft: number;
  /** This request already carries the leaf's Echo — a second 4.01 ends the try. */
  echoed: boolean;
  timer: NodeJS.Timeout;
}

const coapCode = (cls: number, detail: number) => (cls << 5) | detail;
const CHANGED = coapCode(2, 4);
const BAD_REQUEST = coapCode(4, 0);
const UNAUTHORIZED = coapCode(4, 1);
const NOT_IMPLEMENTED = coapCode(5, 1);

/**
 * Cloud side of `proto/docs/cojp-mgmt.md`: the cloud as OSCORE client to
 * a provisioned node, end to end over its PSK_JRC context. Commands are
 * queued in `node_mgmt_commands` and sent through the gateway the node
 * was last seen on; an unanswered round is repeated the next time it
 * shows up, with a growing back-off.
 */
@Injectable()
export class JrcMgmtService implements OnModuleInit, OnModuleDestroy {
  static readonly RESPONSE_TIMEOUT_MS = 30_000;
  static readonly TRIES_PER_ROUND = 3;
  private static readonly MAX_BACKOFF_MS = 60 * 60_000;

  private readonly log = new Logger('JrcMgmt');
  private readonly open = new Map<string, OpenCommand>(); // eui64 hex →
  private readonly busy = new Set<string>(); // eui64 hex with a round in progress
  private readonly inFlight = new Map<string, InFlight>(); // `${eui64 hex}:${token hex}` →
  private readonly lastGateway = new Map<string, string>(); // eui64 hex → gateway code
  // Re-publishes the roster; set by JrcService (which depends on us).
  private onClosed: (() => Promise<void>) | null = null;

  constructor(
    @Inject(NODE_MGMT_STORE) private readonly store: NodeMgmtStore,
    @Inject(JrcPublisherService) private readonly publisher: JrcPublisherService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  async onModuleInit(): Promise<void> {
    for (const cmd of await this.store.loadOpen()) this.open.set(hex(cmd.eui64), cmd);
    if (this.open.size > 0) {
      this.log.log(`${this.open.size} management command(s) pending until their node is seen`);
    }
  }

  onModuleDestroy(): void {
    for (const f of this.inFlight.values()) clearTimeout(f.timer);
  }

  /** Called once a command is answered or the node rejoined. */
  setClosedListener(fn: () => Promise<void>): void {
    this.onClosed = fn;
  }

  /**
   * Queue UNPROVISION for a node the operator released and send it
   * right away when its gateway is known; otherwise it goes out the next
   * time the node is seen.
   */
  async requestUnprovision(args: {
    serial: string;
    eui64: Uint8Array;
    actorUserId: string;
    // Logged by the node; the wire caps it at 32 bytes.
    reason: string;
    // Its retired short address: the roster keeps mapping it until the command closes.
    shortAddr: number | null;
    fallbackGatewayCode?: string | null;
  }): Promise<void> {
    const cmd = await this.store.insertPending({
      serial: args.serial,
      eui64: args.eui64,
      type: NODE_MGMT_UNPROVISION,
      reason: args.reason,
      shortAddr: args.shortAddr,
      createdByUserId: args.actorUserId,
    });
    const eui = hex(args.eui64);
    this.open.set(eui, cmd);
    const gatewayCode = this.lastGateway.get(eui) ?? args.fallbackGatewayCode;
    if (gatewayCode && !this.busy.has(eui)) this.startRound(eui, gatewayCode);
  }

  /** Called for every leaf uplink; a map lookup when nothing is queued. */
  onLeafSeen(gatewayCode: string, euiHex: string): void {
    this.lastGateway.set(euiHex, gatewayCode);
    const cmd = this.open.get(euiHex);
    if (!cmd || this.busy.has(euiHex)) return;
    if (cmd.lastSentAt) {
      const backoff = Math.min(
        JrcMgmtService.RESPONSE_TIMEOUT_MS * 2 ** cmd.failedRounds,
        JrcMgmtService.MAX_BACKOFF_MS,
      );
      if (Date.now() - cmd.lastSentAt.getTime() < backoff) return;
    }
    this.startRound(euiHex, gatewayCode);
  }

  /** The node sent a Join_Request, so it is a pledge again. */
  onJoinRequest(serial: string): void {
    const cmd = [...this.open.values()].find((c) => c.serial === serial);
    if (!cmd) return;
    void this.close(cmd, 'acked', null, { via: 'rejoin' }).catch((err) =>
      this.log.warn(`closing ${serial} on rejoin failed: ${(err as Error).message}`),
    );
  }

  /**
   * A management response from the `cojp` uplink. Returns false when it
   * matches no request in flight (late, duplicate, or not ours).
   */
  async handleResponse(gatewayCode: string, euiHex: string, message: Uint8Array): Promise<boolean> {
    const head = peekCoapHeader(message);
    if (!head) return false;
    const key = `${euiHex}:${hex(head.token)}`;
    const f = this.inFlight.get(key);
    if (!f) return false;

    let res: MgmtResponse;
    try {
      res = decryptResponse(f.ctx, message, f.pivBytes);
    } catch (err) {
      // Forged or corrupted: leave the request open for a genuine answer.
      this.log.warn(`mgmt response from ${f.cmd.serial} rejected: ${(err as Error).message}`);
      return true;
    }
    clearTimeout(f.timer);
    this.inFlight.delete(key);
    this.lastGateway.set(euiHex, gatewayCode);

    if (res.code === CHANGED) {
      await this.close(f.cmd, 'acked', res.code, { via: 'response', gatewayCode });
    } else if (res.code === BAD_REQUEST || res.code === NOT_IMPLEMENTED) {
      await this.close(f.cmd, 'rejected', res.code, { gatewayCode });
    } else if (res.code === UNAUTHORIZED && res.echo && !f.echoed) {
      // The node rebooted and lost its replay window (RFC 8613 B.1.2):
      // same request again, with its Echo and a fresh PIV.
      await this.send(f.eui, gatewayCode, f.triesLeft, res.echo);
    } else {
      this.log.warn(`mgmt response from ${f.cmd.serial}: unexpected code ${codeString(res.code)}`);
      await this.nextTry(f);
    }
    return true;
  }

  private startRound(eui: string, gatewayCode: string): void {
    this.busy.add(eui);
    void this.send(eui, gatewayCode, JrcMgmtService.TRIES_PER_ROUND, null).catch((err) => {
      this.busy.delete(eui);
      this.log.warn(`mgmt send to ${eui} failed: ${(err as Error).message}`);
    });
  }

  private async send(
    eui: string,
    gatewayCode: string,
    triesLeft: number,
    echo: Uint8Array | null,
  ): Promise<void> {
    const cmd = this.open.get(eui);
    if (!cmd) {
      this.busy.delete(eui);
      return;
    }
    const psk = await this.store.pskJrc(cmd.serial);
    if (!psk) {
      // Registry row gone (its commands cascade with it) or never minted.
      this.open.delete(eui);
      this.busy.delete(eui);
      this.log.warn(`mgmt for ${cmd.serial} dropped: no PSK_JRC in the registry`);
      return;
    }
    const ctx = deriveCloudContext(psk, cmd.eui64);
    const piv = await this.store.reserveSsn(cmd.serial);
    let token: Uint8Array;
    do token = new Uint8Array(randomBytes(4));
    while (this.inFlight.has(`${eui}:${hex(token)}`));
    const { message, pivBytes } = encryptRequest(ctx, {
      token,
      messageId: randomInt(0x10000),
      piv,
      payload: mgmtPayload(cmd),
      ...(echo && { echo }),
    });

    const key = `${eui}:${hex(token)}`;
    const timer = setTimeout(() => void this.onTimeout(key), JrcMgmtService.RESPONSE_TIMEOUT_MS);
    timer.unref();
    this.inFlight.set(key, {
      cmd,
      eui,
      gatewayCode,
      ctx,
      pivBytes,
      triesLeft,
      echoed: echo !== null,
      timer,
    });
    this.publisher.publish(gatewayCode, cmd.eui64, message);

    const first = cmd.attempts === 0;
    cmd.attempts += 1;
    cmd.lastSentAt = new Date();
    await this.store.markSent(cmd.id, cmd.lastSentAt);
    if (first) await this.record(cmd, 'node_unprovision_sent', { gatewayCode });
  }

  private async onTimeout(key: string): Promise<void> {
    const f = this.inFlight.get(key);
    if (!f) return;
    this.inFlight.delete(key);
    try {
      await this.nextTry(f);
    } catch (err) {
      this.busy.delete(f.eui);
      this.log.warn(`mgmt retry to ${f.cmd.serial} failed: ${(err as Error).message}`);
    }
  }

  private async nextTry(f: InFlight): Promise<void> {
    if (f.triesLeft > 1) {
      await this.send(f.eui, f.gatewayCode, f.triesLeft - 1, null);
      return;
    }
    f.cmd.failedRounds += 1;
    this.busy.delete(f.eui);
    this.log.log(`mgmt for ${f.cmd.serial} unanswered; retrying when the node is next seen`);
  }

  private async close(
    cmd: OpenCommand,
    status: 'acked' | 'rejected',
    resultCode: number | null,
    detail: Record<string, unknown>,
  ): Promise<void> {
    const eui = hex(cmd.eui64);
    if (this.open.get(eui) !== cmd) return;
    this.open.delete(eui);
    this.busy.delete(eui);
    for (const [key, f] of this.inFlight) {
      if (f.cmd === cmd) {
        clearTimeout(f.timer);
        this.inFlight.delete(key);
      }
    }
    await this.store.finish(cmd.id, status, resultCode);
    await this.record(
      cmd,
      status === 'acked' ? 'node_unprovision_acked' : 'node_unprovision_rejected',
      { ...detail, ...(resultCode !== null && { resultCode: codeString(resultCode) }) },
    );
    this.log.log(`mgmt for ${cmd.serial} ${status}`);
    // Drops the node and its retired address from the roster.
    if (this.onClosed) await this.onClosed();
  }

  private async record(
    cmd: OpenCommand,
    event: GatewayAuditEvent,
    detail: Record<string, unknown>,
  ): Promise<void> {
    await this.audit.record({
      gatewayId: null,
      event,
      detail: { serial: cmd.serial, commandId: cmd.id, ...detail },
    });
  }
}

/** `{1: type, 2: reason}` with integer keys (cojp-mgmt.md). */
function mgmtPayload(cmd: OpenCommand): Uint8Array {
  const body = new Map<number, number | string>([[1, cmd.type]]);
  if (cmd.reason) body.set(2, cmd.reason);
  return cborEncode(body);
}

function codeString(code: number): string {
  return `${code >> 5}.${String(code & 0x1f).padStart(2, '0')}`;
}

function hex(b: Uint8Array): string {
  return Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
}

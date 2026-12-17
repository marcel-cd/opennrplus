// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import { type MacConfig, macApply, type NetworkConfigChange } from '@opennrplus/shared';
import { and, eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { type NetworkRow, network } from '../db/schema/network.js';
import { openNetwork } from '../secrets/network-secrets.js';
import { SecretBox } from '../secrets/secret-box.js';
import { joinKeyFingerprint, LONG_RD_BLOCK_MAX } from './join-network.js';
import { allocateLongRdId, longRdIdHex } from './long-rd-id.js';

/** The network's configuration (rule C2) and what its owner reported; no keys. */
export interface NetworkConfigRow {
  networkId: number | null;
  version: number;
  /** null: the settings file's. */
  channel: number | null;
  /** The MAC configuration the operator set (onrp.cfg.MacConfig); the rest the file's. */
  mac: MacConfig;
  /** Its version: up only when the MAC settings or the airtime change. */
  macVersion: number;
  /** How often the nodes report (C1); null: the file's. */
  reportIntervalS: number | null;
  /** The network's join key as the nodes show it; null before the owner reported it. */
  joinKeyFingerprint: string | null;
  /** The MAC keys' Key Index and a key change as the owner reports it (K2). */
  keyIndex: number;
  rekey: { phase: 'handing_out' | 'grace'; phaseAt: Date; reason: string } | null;
  /** The gateway that runs the network (J3), and whether a new board of it restores it. */
  ownerGatewayId: string | null;
  restoring: boolean;
  rekeyRequests: number;
  stateAt: Date | null;
  nodes: number | null;
  /** The settings version the owner counts and its nodes run (C2); null before it reported. */
  settingsVersion: number | null;
}

/** One MAC key pair under its Key Index (TS 103 636-4 6.4.3.1). */
export interface MacKeyPair {
  index: number;
  integrity: Uint8Array;
  cipher: Uint8Array;
}

/** The network as its owner reported it (doc/cloud/cojp.org): what a follower or a new board gets. */
export interface NetworkParams {
  /** The row's UUID (the roster names the network by it). */
  rowId: string;
  /** The 32-bit DECT NR+ Network ID (TS 103 636-4 4.2.3.1). */
  networkId: number;
  /** MAC security mode 1 integrity key (16 bytes; -4 5.9.1.2). */
  macIntegrityKey: Uint8Array;
  /** MAC security mode 1 cipher key (16 bytes; -4 5.9.1.3). */
  macCipherKey: Uint8Array;
  /** The Key Index of the pair above, the one the gateways seal with. */
  keyIndex: number;
  /** A second pair while a key change runs: the next one, then the previous one. */
  other: MacKeyPair | null;
  /** The join servers' key (J3); null: the owner did not report one. */
  joinKey: Uint8Array | null;
  /** The owner's own Long RD ID and its nodes' range: what a new board of it takes over. */
  sinkLongRdId: number | null;
  range: { first: number; last: number } | null;
}

/** The row's network, emptied: no gateway runs one for this cloud. */
export const NO_NETWORK = {
  networkId: null,
  macIntegrityKey: null,
  macCipherKey: null,
  keyIndex: 0,
  otherKeyIndex: null,
  otherIntegrityKey: null,
  otherCipherKey: null,
  rekeyPhase: null,
  rekeyPhaseAt: null,
  rekeyReason: null,
  joinKey: null,
  sinkLongRdId: null,
  longRdFirst: null,
  longRdLast: null,
  settingsVersion: null,
  nodes: null,
  stateAt: null,
} as const;

/**
 * The single network row. The network lives in its gateway
 * (doc/architecture.org J3): the cloud makes none; the row mirrors the
 * gateway that runs it (network-state.service.ts) and names it.
 */
@Injectable()
export class NetworkService {
  private readonly log = new Logger('Network');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(SecretBox) private readonly box: SecretBox,
  ) {}

  /**
   * The network row, its keys opened (they are kept encrypted); the
   * baseline migration inserts it, this re-creates it if deleted.
   */
  async ensureRow(): Promise<NetworkRow> {
    await this.db.insert(network).values({}).onConflictDoNothing({ target: network.singleton });
    const [row] = await this.db.select().from(network).where(eq(network.singleton, 1)).limit(1);
    if (!row) throw new Error('network row missing after insert');
    return openNetwork(this.box, row);
  }

  /** The network as the owner reported it, else null. */
  async read(): Promise<NetworkParams | null> {
    const [row] = await this.db.select().from(network).where(eq(network.singleton, 1)).limit(1);
    return row ? toParams(openNetwork(this.box, row)) : null;
  }

  /** The configuration as stored. */
  async config(): Promise<NetworkConfigRow> {
    return toConfig(await this.ensureRow());
  }

  /**
   * Change the configuration: a field to a value, `null` back to the
   * settings file's (undefined: unchanged). The version counts up, also
   * when nothing changed (the operator asked for a push); the MAC
   * configuration's only when the change has MAC settings or airtime.
   */
  async changeConfig(change: NetworkConfigChange): Promise<NetworkConfigRow> {
    const row = await this.ensureRow();
    const mac = macApply(row.macConfig, change.mac, change.airtime);
    await this.db
      .update(network)
      .set({
        channel: change.channel === undefined ? row.channel : change.channel,
        macConfig: mac,
        reportIntervalS:
          change.reportIntervalS === undefined ? row.reportIntervalS : change.reportIntervalS,
        configVersion: sql`${network.configVersion} + 1`,
        ...(change.mac !== undefined || change.airtime !== undefined
          ? { macVersion: sql`${network.macVersion} + 1` }
          : {}),
        updatedAt: new Date(),
      })
      .where(eq(network.singleton, 1));
    return this.config();
  }

  /**
   * The gateway runs the network from now on (J3: the first one added).
   * What a removed owner left in the row goes; its requests counted anew.
   */
  async takeOwner(gatewayId: string): Promise<void> {
    await this.ensureRow();
    await this.db
      .update(network)
      .set({
        ...NO_NETWORK,
        ownerGatewayId: gatewayId,
        ownerRestoring: false,
        rekeyRequests: 0,
        configVersion: sql`${network.configVersion} + 1`,
        updatedAt: new Date(),
      })
      .where(eq(network.singleton, 1));
    this.log.log(`gateway ${gatewayId} runs the network`);
  }

  /** A new board of the owner: it gets the row's network (RESTORE) until it reports it. */
  async restoreTo(gatewayId: string): Promise<void> {
    await this.db
      .update(network)
      .set({ ownerRestoring: true, updatedAt: new Date() })
      .where(and(eq(network.singleton, 1), eq(network.ownerGatewayId, gatewayId)));
  }

  /** The owner leaves: its network goes with it, the row is emptied. True if it was the owner. */
  async ownerLeft(gatewayId: string): Promise<boolean> {
    const [row] = await this.db
      .update(network)
      .set({
        ...NO_NETWORK,
        ownerGatewayId: null,
        ownerRestoring: false,
        configVersion: sql`${network.configVersion} + 1`,
        updatedAt: new Date(),
      })
      .where(and(eq(network.singleton, 1), eq(network.ownerGatewayId, gatewayId)))
      .returning({ id: network.id });
    if (row) this.log.log(`gateway ${gatewayId} left with its network: the row is empty`);
    return !!row;
  }

  /** The operator asks the owner for new keys (K2); the new count, null without an owner. */
  async requestRekey(): Promise<number | null> {
    const [row] = await this.db
      .update(network)
      .set({
        rekeyRequests: sql`${network.rekeyRequests} + 1`,
        configVersion: sql`${network.configVersion} + 1`,
        updatedAt: new Date(),
      })
      .where(and(eq(network.singleton, 1), sql`${network.ownerGatewayId} IS NOT NULL`))
      .returning({ n: network.rekeyRequests });
    return row?.n ?? null;
  }

  /**
   * A follower's block of Long RD IDs for the nodes it admits:
   * the lowest free one at the first call, the stored one afterwards; null
   * when all are taken or the row is gone.
   */
  async gatewayBlock(gatewayId: string): Promise<number | null> {
    return this.db.transaction(async (tx) => {
      const [gw] = await tx
        .select({ block: gateways.longRdBlock })
        .from(gateways)
        .where(eq(gateways.id, gatewayId))
        .for('update');
      if (!gw) return null;
      if (gw.block != null) return gw.block;
      const free = await tx.execute<{ b: number | null }>(sql`
        SELECT min(b)::int AS b FROM generate_series(1, ${LONG_RD_BLOCK_MAX}) AS b
        WHERE b NOT IN (SELECT long_rd_block FROM gateways WHERE long_rd_block IS NOT NULL)`);
      const block = free.rows[0]?.b ?? null;
      if (block == null) return null;
      await tx.update(gateways).set({ longRdBlock: block }).where(eq(gateways.id, gatewayId));
      this.log.log(`gateway ${gatewayId} Long RD ID block ${block}`);
      return block;
    });
  }

  /**
   * A follower's Long RD ID: allocated at its first NetworkConfig, the
   * stored one afterwards. Null once the counter is used up or the row is gone.
   */
  async gatewayLongRdId(gatewayId: string): Promise<number | null> {
    return this.db.transaction(async (tx) => {
      // Locked, so two concurrent enrols of one gateway can't both allocate.
      const [gw] = await tx
        .select({ longRdId: gateways.longRdId })
        .from(gateways)
        .where(eq(gateways.id, gatewayId))
        .for('update');
      if (!gw) return null;
      if (gw.longRdId != null) return gw.longRdId;
      const addr = await allocateLongRdId(tx);
      if (addr == null) return null;
      await tx.update(gateways).set({ longRdId: addr }).where(eq(gateways.id, gatewayId));
      this.log.log(`gateway ${gatewayId} Long RD ID ${longRdIdHex(addr)}`);
      return addr;
    });
  }
}

export function toConfig(row: NetworkRow): NetworkConfigRow {
  return {
    networkId: row.networkId,
    version: row.configVersion,
    channel: row.channel,
    mac: row.macConfig,
    macVersion: row.macVersion,
    reportIntervalS: row.reportIntervalS,
    joinKeyFingerprint: row.joinKey ? joinKeyFingerprint(row.joinKey) : null,
    keyIndex: row.keyIndex,
    rekey:
      row.rekeyPhase && row.rekeyPhaseAt
        ? { phase: row.rekeyPhase, phaseAt: row.rekeyPhaseAt, reason: row.rekeyReason ?? '' }
        : null,
    ownerGatewayId: row.ownerGatewayId,
    restoring: row.ownerRestoring,
    rekeyRequests: row.rekeyRequests,
    stateAt: row.stateAt,
    nodes: row.nodes,
    settingsVersion: row.settingsVersion,
  };
}

export function toParams(row: NetworkRow): NetworkParams | null {
  if (row.networkId == null || row.macIntegrityKey == null || row.macCipherKey == null) {
    return null;
  }
  const other =
    row.otherKeyIndex != null && row.otherIntegrityKey && row.otherCipherKey
      ? {
          index: row.otherKeyIndex,
          integrity: new Uint8Array(row.otherIntegrityKey),
          cipher: new Uint8Array(row.otherCipherKey),
        }
      : null;
  return {
    rowId: row.id,
    networkId: row.networkId,
    macIntegrityKey: new Uint8Array(row.macIntegrityKey),
    macCipherKey: new Uint8Array(row.macCipherKey),
    keyIndex: row.keyIndex,
    other,
    joinKey: row.joinKey ? new Uint8Array(row.joinKey) : null,
    sinkLongRdId: row.sinkLongRdId,
    range:
      row.longRdFirst != null && row.longRdLast != null
        ? { first: row.longRdFirst, last: row.longRdLast }
        : null,
  };
}

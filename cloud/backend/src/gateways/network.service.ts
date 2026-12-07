// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';
import { Inject, Injectable, Logger } from '@nestjs/common';
import { type MacConfig, macApply, type NetworkConfigChange } from '@opennrplus/shared';
import { eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { type NetworkRow, network } from '../db/schema/network.js';
import { joinKeyFingerprint, LONG_RD_BLOCK_MAX, newJoinKey } from './join-network.js';
import { allocateLongRdId, longRdIdHex } from './long-rd-id.js';
import { randomNetworkId } from './network-id.js';

/** The network's configuration (rule C2, plan 2.4); no keys. */
export interface NetworkConfigRow {
  networkId: number | null;
  version: number;
  /** null: the settings file's (plan 4.10b). */
  channel: number | null;
  /** The MAC configuration the operator set (onrp.cfg.MacConfig); the rest the file's. */
  mac: MacConfig;
  /** Its version: up only when the MAC settings or the airtime change. */
  macVersion: number;
  /** How often the nodes report (C1, plan 5.3); null: the file's. */
  reportIntervalS: number | null;
  /** The network's join key as the nodes show it; null before it exists. */
  joinKeyFingerprint: string | null;
  /** The MAC keys' Key Index and a running rekey (K2, plan 5.5). */
  keyIndex: number;
  rekey: { phase: 'handing_out' | 'grace'; phaseAt: Date; reason: string } | null;
}

/** One MAC key pair under its Key Index (TS 103 636-4 6.4.3.1). */
export interface MacKeyPair {
  index: number;
  integrity: Uint8Array;
  cipher: Uint8Array;
}

/** The network's parameters (doc/cloud/cojp.org). */
export interface NetworkParams {
  /** The row's UUID (the roster names the network by it). */
  rowId: string;
  /** The 32-bit DECT NR+ Network ID (TS 103 636-4 4.2.3.1). */
  networkId: number;
  /** MAC security mode 1 integrity key (16 bytes; -4 5.9.1.2). */
  macIntegrityKey: Uint8Array;
  /** MAC security mode 1 cipher key (16 bytes; -4 5.9.1.3). */
  macCipherKey: Uint8Array;
  /** The Key Index of the pair above, the one the gateways seal with (plan 5.5). */
  keyIndex: number;
  /** A second pair while a rekey runs: the next one, then the previous one. */
  other: MacKeyPair | null;
}

/**
 * The single network row: created and keyed on the first gateway enrol,
 * read by every later enrol and by the JRC's Join_Response. One network,
 * no per-tenant allocator: the Network ID and the MAC security keys.
 */
@Injectable()
export class NetworkService {
  private readonly log = new Logger('Network');

  constructor(@Inject(DB) private readonly db: Db) {}

  /** The network row; the baseline migration inserts it, this re-creates it if deleted. */
  async ensureRow(): Promise<NetworkRow> {
    await this.db.insert(network).values({}).onConflictDoNothing({ target: network.singleton });
    const [row] = await this.db.select().from(network).where(eq(network.singleton, 1)).limit(1);
    if (!row) throw new Error('network row missing after insert');
    return row;
  }

  /** The keys if allocated, else null. Never allocates. */
  async read(): Promise<NetworkParams | null> {
    const [row] = await this.db.select().from(network).where(eq(network.singleton, 1)).limit(1);
    return row ? toParams(row) : null;
  }

  /**
   * Idempotent: the existing keys, or freshly allocated ones. The UPDATE is
   * guarded by `network_id IS NULL`, so two concurrent first enrols race
   * harmlessly — the loser re-reads.
   */
  async getOrAllocate(): Promise<NetworkParams> {
    const row = await this.ensureRow();
    const existing = toParams(row);
    if (existing) return existing;

    const [updated] = await this.db
      .update(network)
      .set({
        // Random: two installations in radio range must not share it.
        networkId: randomNetworkId(),
        macIntegrityKey: randomBytes(16),
        macCipherKey: randomBytes(16),
        updatedAt: new Date(),
      })
      .where(sql`${network.singleton} = 1 AND ${network.networkId} IS NULL`)
      .returning();
    const keys = updated ? toParams(updated) : await this.read();
    if (!keys) throw new Error('network key allocation failed');
    if (updated) {
      this.log.log(
        `allocated network keys, Network ID 0x${keys.networkId.toString(16).padStart(8, '0')}`,
      );
    }
    return keys;
  }

  /** The configuration as stored. */
  async config(): Promise<NetworkConfigRow> {
    const row = await this.ensureRow();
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
    };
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
   * Replace the Network ID and the keys (an import, e.g. of a bench
   * network's values). Every node with the old ones loses the network.
   */
  async importParams(p: {
    networkId: number;
    macIntegrityKey: Uint8Array;
    macCipherKey: Uint8Array;
  }): Promise<void> {
    await this.ensureRow();
    await this.db
      .update(network)
      .set({
        networkId: p.networkId,
        macIntegrityKey: p.macIntegrityKey,
        macCipherKey: p.macCipherKey,
        configVersion: sql`${network.configVersion} + 1`,
        updatedAt: new Date(),
      })
      .where(eq(network.singleton, 1));
    this.log.warn(
      `network ID and keys replaced: Network ID 0x${p.networkId.toString(16).padStart(8, '0')}`,
    );
  }

  /**
   * The network's join key (plan 3.4c): made at the first call, the
   * stored one afterwards. The UPDATE is guarded by `join_key IS NULL`, so
   * two first calls agree on one key.
   */
  async joinKey(): Promise<Uint8Array> {
    const row = await this.ensureRow();
    if (row.joinKey) return new Uint8Array(row.joinKey);
    const [made] = await this.db
      .update(network)
      .set({ joinKey: newJoinKey(), updatedAt: new Date() })
      .where(sql`${network.singleton} = 1 AND ${network.joinKey} IS NULL`)
      .returning({ joinKey: network.joinKey });
    if (made?.joinKey) {
      this.log.log("made the network's join key");
      return new Uint8Array(made.joinKey);
    }
    const again = await this.ensureRow();
    if (!again.joinKey) throw new Error('join key missing after allocation');
    return new Uint8Array(again.joinKey);
  }

  /**
   * The gateway's block of Long RD IDs for the nodes it admits (plan 3.4c):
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
   * The gateway's Long RD ID: allocated at the first enrol, the stored
   * one afterwards. Null once the counter is used up or the row is gone.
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

function toParams(row: NetworkRow): NetworkParams | null {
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
  };
}

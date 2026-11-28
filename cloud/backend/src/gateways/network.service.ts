// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';
import { Inject, Injectable, Logger } from '@nestjs/common';
import { eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { type NetworkRow, network } from '../db/schema/network.js';
import { pickNextPan } from './fleet-pan.js';
import { allocateShortAddr, shortAddrHex } from './short-addr.js';

export interface NetworkKeys {
  networkId: string;
  fleetId: number;
  fleetPan: number;
  /** Beacon MIC key (16 bytes), the interim K1. */
  fleetK1Key: Uint8Array;
  /** Data ENC+MIC key (16 bytes), the interim K2. */
  fleetK2Key: Uint8Array;
}

/**
 * The single network row: created and keyed on the first gateway enrol,
 * read by every later enrol and by the JRC's Join_Response. One network,
 * no per-tenant allocator. The key material is the interim `_001` set
 * (K1 / K2 / PAN); task 3.2 swaps in the OpenNR+ parameters.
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
  async read(): Promise<NetworkKeys | null> {
    const [row] = await this.db.select().from(network).where(eq(network.singleton, 1)).limit(1);
    return row ? toKeys(row) : null;
  }

  /**
   * Idempotent: the existing keys, or freshly allocated ones. The UPDATE is
   * guarded by `fleet_pan IS NULL`, so two concurrent first enrols race
   * harmlessly — the loser re-reads.
   */
  async getOrAllocate(): Promise<NetworkKeys> {
    const row = await this.ensureRow();
    const existing = toKeys(row);
    if (existing) return existing;

    const [updated] = await this.db
      .update(network)
      .set({
        // Random, so ids in logs say nothing about allocation order.
        fleetId: randomBytes(4).readUInt32BE(0),
        fleetPan: pickNextPan(null),
        fleetK1Key: randomBytes(16),
        fleetK2Key: randomBytes(16),
        updatedAt: new Date(),
      })
      .where(sql`${network.singleton} = 1 AND ${network.fleetPan} IS NULL`)
      .returning();
    const keys = updated ? toKeys(updated) : await this.read();
    if (!keys) throw new Error('network key allocation failed');
    if (updated) {
      this.log.log(
        `allocated network keys id=${keys.fleetId} pan=0x${keys.fleetPan.toString(16).padStart(4, '0')}`,
      );
    }
    return keys;
  }

  /**
   * The gateway's short address: allocated at the first enrol, the stored
   * one afterwards. Null once the counter is used up or the row is gone.
   */
  async gatewayShortAddr(gatewayId: string): Promise<number | null> {
    return this.db.transaction(async (tx) => {
      // Locked, so two concurrent enrols of one gateway can't both allocate.
      const [gw] = await tx
        .select({ shortAddr: gateways.shortAddr })
        .from(gateways)
        .where(eq(gateways.id, gatewayId))
        .for('update');
      if (!gw) return null;
      if (gw.shortAddr != null) return gw.shortAddr;
      const addr = await allocateShortAddr(tx);
      if (addr == null) return null;
      await tx.update(gateways).set({ shortAddr: addr }).where(eq(gateways.id, gatewayId));
      this.log.log(`gateway ${gatewayId} short address ${shortAddrHex(addr)}`);
      return addr;
    });
  }
}

function toKeys(row: NetworkRow): NetworkKeys | null {
  if (
    row.fleetId == null ||
    row.fleetPan == null ||
    row.fleetK1Key == null ||
    row.fleetK2Key == null
  ) {
    return null;
  }
  return {
    networkId: row.id,
    fleetId: row.fleetId,
    fleetPan: row.fleetPan,
    fleetK1Key: new Uint8Array(row.fleetK1Key),
    fleetK2Key: new Uint8Array(row.fleetK2Key),
  };
}

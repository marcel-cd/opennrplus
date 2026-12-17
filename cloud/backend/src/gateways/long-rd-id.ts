// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { and, lte, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { network } from '../db/schema/network.js';
import { LAST_SINK_LONG_RD_ID } from './join-network.js';

// Addresses from the network counter. The name is the `_001` one; in
// OpenNR+ they are the Long RD IDs of nodes and gateways (TS 103 636-4
// 4.2.3.2: 0, 0xFFFFFFFE and 0xFFFFFFFF are reserved), kept to 16 bits.
export const FIRST_LONG_RD_ID = 0x0001;
export const LAST_LONG_RD_ID = 0xefff;

export type DbOrTx = Db | Parameters<Parameters<Db['transaction']>[0]>[0];

/**
 * A gateway's own Long RD ID (the sink's) from the network counter, or null
 * once it is used up (or the network row doesn't exist yet). The sinks
 * stay below the nodes' blocks (0x0001..0x00FF, join-network.ts). One
 * statement, so concurrent enrols never get the same value.
 */
export async function allocateLongRdId(db: DbOrTx): Promise<number | null> {
  const [row] = await db
    .update(network)
    .set({ nextLongRdId: sql`${network.nextLongRdId} + 1` })
    .where(and(sql`${network.singleton} = 1`, lte(network.nextLongRdId, LAST_SINK_LONG_RD_ID)))
    .returning({ addr: sql<number>`${network.nextLongRdId} - 1` });
  return row ? Number(row.addr) : null;
}

export function longRdIdHex(addr: number): string {
  return `0x${addr.toString(16).padStart(4, '0')}`;
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { and, lte, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { network } from '../db/schema/network.js';

// Short addresses from the network counter (interim 802.15.4 short
// addresses; 0xF000-0xFFFD are pledges' provisional addresses, 0xFFFE,
// 0xFFFF and 0x0000 reserved). Task 3.2 replaces them with the Long RD ID.
export const FIRST_SHORT_ADDR = 0x0001;
export const LAST_SHORT_ADDR = 0xefff;

export type DbOrTx = Db | Parameters<Parameters<Db['transaction']>[0]>[0];

/**
 * Next address from the network counter, or null once it is used up (or
 * the network row doesn't exist yet). One statement, so concurrent joins
 * and enrols never get the same value.
 */
export async function allocateShortAddr(db: DbOrTx): Promise<number | null> {
  const [row] = await db
    .update(network)
    .set({ nextShortAddr: sql`${network.nextShortAddr} + 1` })
    .where(and(sql`${network.singleton} = 1`, lte(network.nextShortAddr, LAST_SHORT_ADDR)))
    .returning({ addr: sql<number>`${network.nextShortAddr} - 1` });
  return row ? Number(row.addr) : null;
}

export function shortAddrHex(addr: number): string {
  return `0x${addr.toString(16).padStart(4, '0')}`;
}

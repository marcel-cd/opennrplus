// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { bigint, check, customType, integer, pgTable, timestamp, uuid } from 'drizzle-orm/pg-core';

// Drizzle has no stock bytea; surface Uint8Array, take the driver's Buffer.
export const bytea = customType<{ data: Uint8Array; driverData: Buffer }>({
  dataType() {
    return 'bytea';
  },
});

/**
 * The one network this cloud runs; a single row (`singleton` = true). Holds
 * the fleet binding sent at gateway enrol and in the Join_Response, and the
 * short-address counter. The columns are the interim `_001` ones (PAN,
 * K1 / K2, 802.15.4 short address); task 3.2 replaces them with the OpenNR+
 * parameters (network ID, MAC security keys, Long RD ID).
 */
export const network = pgTable(
  'network',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    // Pins the table to one row (unique + check below).
    singleton: integer('singleton').notNull().default(1).unique(),
    // Allocated on the first gateway enrol; NULL until then.
    fleetId: bigint('fleet_id', { mode: 'number' }),
    fleetPan: integer('fleet_pan'),
    fleetK1Key: bytea('fleet_k1_key'),
    fleetK2Key: bytea('fleet_k2_key'),
    // Next short address for a node or gateway. Only counts up: a released
    // address is retired, so the security nonce (address + counter) never
    // repeats under the same key.
    nextShortAddr: integer('next_short_addr').notNull().default(1),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    singletonOne: check('network_singleton', sql`${t.singleton} = 1`),
    // 0xF000 = exhausted.
    nextShortAddrRange: check(
      'network_next_short_addr_range',
      sql`${t.nextShortAddr} BETWEEN 1 AND 61440`,
    ),
  }),
);

export type NetworkRow = typeof network.$inferSelect;

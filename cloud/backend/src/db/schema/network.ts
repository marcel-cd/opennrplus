// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  bigint,
  check,
  customType,
  integer,
  jsonb,
  pgTable,
  text,
  timestamp,
  uuid,
} from 'drizzle-orm/pg-core';

// Drizzle has no stock bytea; surface Uint8Array, take the driver's Buffer.
export const bytea = customType<{ data: Uint8Array; driverData: Buffer }>({
  dataType() {
    return 'bytea';
  },
});

/**
 * The one network this cloud runs; a single row (`singleton` = true). Holds
 * what the gateways get at enrol and the nodes in the Join_Response (the
 * Network ID and the MAC security keys, doc/cloud/cojp.md), and the counter
 * the Long RD IDs of nodes and gateways come from.
 */
export const network = pgTable(
  'network',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    // Pins the table to one row (unique + check below).
    singleton: integer('singleton').notNull().default(1).unique(),
    // Allocated on the first gateway enrol; NULL until then. The 32-bit
    // DECT NR+ Network ID (TS 103 636-4 4.2.3.1) and the MAC security mode 1
    // keys (5.9.1), 16 octets each.
    networkId: bigint('network_id', { mode: 'number' }),
    macIntegrityKey: bytea('mac_integrity_key'),
    macCipherKey: bytea('mac_cipher_key'),
    // The rekey (K2, plan 5.5): the Key Index of the pair above (TS 103
    // 636-4 6.4.3.1), the one the gateways seal with; a second pair while
    // a rekey runs — the next one while it is handed out to the nodes
    // ('handing_out'), the previous one in the grace after the switch
    // ('grace') — the phase's start and why the rekey started.
    keyIndex: integer('key_index').notNull().default(0),
    otherKeyIndex: integer('other_key_index'),
    otherIntegrityKey: bytea('other_integrity_key'),
    otherCipherKey: bytea('other_cipher_key'),
    rekeyPhase: text('rekey_phase').$type<'handing_out' | 'grace'>(),
    rekeyPhaseAt: timestamp('rekey_phase_at', { withTimezone: true }),
    rekeyReason: text('rekey_reason'),
    // The network's join key (plan 3.4c, J3): the join servers' P-256
    // private key, 32 octets, the same at every gateway; made when a
    // gateway first needs it.
    joinKey: bytea('join_key'),
    // Next Long RD ID for a gateway (the sink's; TS 103 636-4 4.2.3.2),
    // 0x0001..0x00FF; the nodes' come from each gateway's block
    // (gateways.long_rd_block, plan 3.4c). Only counts up.
    nextLongRdId: integer('next_long_rd_id').notNull().default(1),
    // The network configuration (rule C2, plan 2.4): its version, counted
    // up on every change; the operating channel (0 = the radio scans); the
    // MAC configuration keys the operator set (doc/stack/mac.md,
    // Configuration), by name. Channel and report interval NULL, a key
    // not set: the gateways' settings file's (plan 4.10b).
    configVersion: integer('config_version').notNull().default(1),
    channel: integer('channel'),
    // How often the nodes report (C1, plan 01 5.3): to the gateways in the
    // NetworkConfig, from their join servers to each node in the Join
    // Response.
    reportIntervalS: integer('report_interval_s'),
    macConfig: jsonb('mac_config').$type<Record<string, number>>().notNull().default({}),
    // Diagnostics on command (plan 01 6.2): until when, how often, since
    // when; NULL off. Kept so a restart of the backend keeps telling the
    // nodes that report while it runs.
    diagUntil: timestamp('diag_until', { withTimezone: true }),
    diagIntervalS: integer('diag_interval_s'),
    diagStartedAt: timestamp('diag_started_at', { withTimezone: true }),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    singletonOne: check('network_singleton', sql`${t.singleton} = 1`),
    // 0xF000 = exhausted (the allocation keeps to 0x0001..0xEFFF).
    nextLongRdIdRange: check(
      'network_next_long_rd_id_range',
      sql`${t.nextLongRdId} BETWEEN 1 AND 61440`,
    ),
    keyIndexRange: check(
      'network_key_index_range',
      sql`${t.keyIndex} BETWEEN 0 AND 3 AND (${t.otherKeyIndex} IS NULL OR ${t.otherKeyIndex} BETWEEN 0 AND 3)`,
    ),
  }),
);

export type NetworkRow = typeof network.$inferSelect;

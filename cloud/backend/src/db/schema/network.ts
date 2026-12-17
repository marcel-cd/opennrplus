// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { MacConfig } from '@opennrplus/shared';
import { sql } from 'drizzle-orm';
import {
  bigint,
  boolean,
  check,
  customType,
  integer,
  jsonb,
  pgTable,
  smallint,
  text,
  timestamp,
  uuid,
} from 'drizzle-orm/pg-core';
import { gateways } from './gateways.js';

// Drizzle has no stock bytea; surface Uint8Array, take the driver's Buffer.
export const bytea = customType<{ data: Uint8Array; driverData: Buffer }>({
  dataType() {
    return 'bytea';
  },
});

/**
 * The one network of this cloud; a single row (`singleton` = true). The
 * network lives in its gateway (doc/architecture.org J3): the row mirrors
 * what the gateway that runs it reports (its NetworkState: Network ID, MAC
 * keys, key change, join key, block) — what the cloud shows, gives the
 * gateways that follow it, and keeps as the backup a replacement board
 * takes over. Beside that the operator's settings (rule C2), the requests
 * for new keys, and the counter the followers' Long RD IDs come from.
 */
export const network = pgTable(
  'network',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    // Pins the table to one row (unique + check below).
    singleton: integer('singleton').notNull().default(1).unique(),
    // The gateway that runs the network (J3): the first one added, or the
    // board that replaced it. NULL: none — the row's network is empty.
    ownerGatewayId: uuid('owner_gateway_id').references(() => gateways.id, {
      onDelete: 'set null',
    }),
    // Its board was replaced: the new one gets the network (RESTORE) until
    // its NetworkState shows this Network ID.
    ownerRestoring: boolean('owner_restoring').notNull().default(false),
    // From the owner's NetworkState; NULL until it reported. The 32-bit
    // DECT NR+ Network ID (TS 103 636-4 4.2.3.1) and the MAC security mode 1
    // keys (5.9.1), 16 octets each.
    networkId: bigint('network_id', { mode: 'number' }),
    macIntegrityKey: bytea('mac_integrity_key'),
    macCipherKey: bytea('mac_cipher_key'),
    // A key change (K2), run by the owner: the Key Index of the pair above
    // (TS 103 636-4 6.4.3.1), the one the gateways seal with; a second pair
    // while one runs — the next one while it is handed out to the nodes
    // ('handing_out'), the previous one in the grace after the switch
    // ('grace') — the phase's start and why the change began.
    keyIndex: integer('key_index').notNull().default(0),
    otherKeyIndex: integer('other_key_index'),
    otherIntegrityKey: bytea('other_integrity_key'),
    otherCipherKey: bytea('other_cipher_key'),
    rekeyPhase: text('rekey_phase').$type<'handing_out' | 'grace'>(),
    rekeyPhaseAt: timestamp('rekey_phase_at', { withTimezone: true }),
    rekeyReason: text('rekey_reason'),
    // How often the operator asked for new keys (K2): to the owner in its
    // NetworkConfig; it starts a key change when this is above the count it
    // took.
    rekeyRequests: integer('rekey_requests').notNull().default(0),
    // The network's join key (J3): the join servers' P-256
    // private key, 32 octets, the same at every gateway; the owner's.
    joinKey: bytea('join_key'),
    // How the keys above are kept (doc/gateway/network-owner.org, "The
    // cloud"): 1 encrypted with SECRETS_KEY, bound to this row and column
    // (secrets/secret-box.ts; 29 octets longer than the key), 0 plain as
    // written before — encrypted once at the backend's start.
    secretsVersion: smallint('secrets_version').notNull().default(0),
    // The owner's own Long RD ID (the sink's, TS 103 636-4 4.2.3.2) and the
    // Long RD IDs it gives its nodes: what a replacement board takes over.
    sinkLongRdId: integer('sink_long_rd_id'),
    longRdFirst: integer('long_rd_first'),
    longRdLast: integer('long_rd_last'),
    // What the owner last reported beside: the settings version it counts
    // (C2), the nodes in its registry, when.
    settingsVersion: integer('settings_version'),
    nodes: integer('nodes'),
    stateAt: timestamp('state_at', { withTimezone: true }),
    // Next Long RD ID for a gateway that follows (the sink's; TS 103 636-4
    // 4.2.3.2), 0x0001..0x00FF, kept above the owner's; the nodes' come
    // from each gateway's block (gateways.long_rd_block). Only counts up.
    nextLongRdId: integer('next_long_rd_id').notNull().default(1),
    // The network configuration (rule C2): its version, counted
    // up on every change; the operating channel (0 = the radio scans); the
    // MAC configuration the operator set (doc/stack/mac.org, Configuration):
    // an onrp.cfg.MacConfig as JSON, the fields by group, the airtime by
    // profile number. Channel and report interval NULL, a
    // field not set: the gateways' settings file's.
    configVersion: integer('config_version').notNull().default(1),
    // The MacConfig's own version (its `version` field): counted up only
    // when the operator changes the MAC settings or the airtime, so a node
    // gets settings only when they changed — not on every key phase or
    // channel change.
    macVersion: integer('mac_version').notNull().default(1),
    channel: integer('channel'),
    // How often the nodes report (C1): to the gateways in the
    // NetworkConfig, from their join servers to each node in the Join
    // Response.
    reportIntervalS: integer('report_interval_s'),
    macConfig: jsonb('mac_config').$type<MacConfig>().notNull().default({}),
    // Diagnostics On / Off, kept so on stays on over a
    // restart of the backend; the operator's interval, NULL: the settings
    // file's. The rounds themselves are never stored.
    diagOn: boolean('diag_on').notNull().default(false),
    diagIntervalS: integer('diag_interval_s'),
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

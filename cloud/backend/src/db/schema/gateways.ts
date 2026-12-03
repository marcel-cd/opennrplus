// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  check,
  integer,
  jsonb,
  pgTable,
  smallint,
  text,
  timestamp,
  uniqueIndex,
  uuid,
} from 'drizzle-orm/pg-core';

export const gateways = pgTable(
  'gateways',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    // Topic name (`tb/<code>/…`); defaults to the serial at claim.
    code: text('code').notNull(),
    name: text('name'),
    description: text('description'),
    color: text('color').notNull().default('#1d6fb5'),
    // Cloud wall-clock of the last gw/status (presence).
    lastSeenAt: timestamp('last_seen_at', { withTimezone: true }),
    // Gateway-reported `ts`; diverges from last_seen_at without NTP / RTC.
    reportedAt: timestamp('reported_at', { withTimezone: true }),
    firmware: text('firmware'),
    // Registered hardware model, copied from `gateway_registry` at claim.
    hwModel: smallint('hw_model'),
    // The model the gateway itself reports in gw/status; NULL / 0 = unset.
    // A disagreement with `hw_model` is audited as `hw_model_mismatch`.
    reportedHwModel: smallint('reported_hw_model'),
    uptimeSec: integer('uptime_sec'),
    nodeCount: integer('node_count'),
    meshDepth: integer('mesh_depth'),
    // Joining at the gateway from its last gw/status (plan 3.4d2): seconds
    // left then (0 closed, -1 until closed), which window (local / remote).
    joiningLeftSec: integer('joining_left_sec'),
    joiningHow: text('joining_how'),
    // Its airtime policies (plan 4.7) from the last gw/status that carried
    // them: AirtimePolicyReport[] (@opennrplus/shared); NULL until then.
    airtimePolicies: jsonb('airtime_policies'),
    // What it was built with (plan 4.10b) from its last gw/settings:
    // GatewaySettingsReport (@opennrplus/shared); NULL until then.
    settings: jsonb('settings'),
    settingsAt: timestamp('settings_at', { withTimezone: true }),
    region: text('region'),
    sortOrder: integer('sort_order').notNull().default(0),
    // Its Long RD ID (the sink's) from the network counter, allocated at the
    // first enrol and sent in the enrol response.
    longRdId: integer('long_rd_id'),
    // Its block of Long RD IDs for the nodes it admits (plan 3.4c,
    // gateways/join-network.ts): block b is b × 0x100 .. b × 0x100 + 0xFF.
    longRdBlock: integer('long_rd_block'),
    serial: text('serial'),
    status: text('status').notNull().default('claimed'),
    claimedAt: timestamp('claimed_at', { withTimezone: true }),
    enrolledAt: timestamp('enrolled_at', { withTimezone: true }),
    revokedAt: timestamp('revoked_at', { withTimezone: true }),
    certSerial: text('cert_serial'),
    certPem: text('cert_pem'),
    certFingerprint: text('cert_fingerprint'),
    certExpiresAt: timestamp('cert_expires_at', { withTimezone: true }),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    codeUnique: uniqueIndex('gateways_code').on(t.code),
    serialUnique: uniqueIndex('gateways_serial').on(t.serial).where(sql`${t.serial} IS NOT NULL`),
    longRdIdUnique: uniqueIndex('gateways_long_rd_id')
      .on(t.longRdId)
      .where(sql`${t.longRdId} IS NOT NULL`),
    longRdIdRange: check('gateways_long_rd_id_range', sql`${t.longRdId} BETWEEN 1 AND 61439`),
    longRdBlockUnique: uniqueIndex('gateways_long_rd_block')
      .on(t.longRdBlock)
      .where(sql`${t.longRdBlock} IS NOT NULL`),
    longRdBlockRange: check(
      'gateways_long_rd_block_range',
      sql`${t.longRdBlock} BETWEEN 1 AND 239`,
    ),
  }),
);

export type GatewayRow = typeof gateways.$inferSelect;

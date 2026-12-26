// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { GatewayUpdate } from '@opennrplus/shared';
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
    // Topic name (`tb/<code>/…`) and the certificate's CN; given when it is added.
    code: text('code').notNull(),
    name: text('name'),
    description: text('description'),
    color: text('color').notNull().default('#1d6fb5'),
    // Cloud wall-clock of the last gw/status (presence).
    lastSeenAt: timestamp('last_seen_at', { withTimezone: true }),
    // Gateway-reported `ts`; diverges from last_seen_at without NTP / RTC.
    reportedAt: timestamp('reported_at', { withTimezone: true }),
    firmware: text('firmware'),
    // Its radio's image version from the last gw/status that said it.
    radioFirmware: text('radio_firmware'),
    // Its last own update (rule U1): what the last `gateway_update` audit
    // row says, GatewayUpdate (@opennrplus/shared); NULL: none yet.
    update: jsonb('last_update').$type<GatewayUpdate>(),
    // The hardware model it said in its hello when it was added.
    hwModel: smallint('hw_model'),
    // The model the gateway itself reports in gw/status; NULL / 0 = unset.
    // A disagreement with `hw_model` is audited as `hw_model_mismatch`.
    reportedHwModel: smallint('reported_hw_model'),
    uptimeSec: integer('uptime_sec'),
    nodeCount: integer('node_count'),
    meshDepth: integer('mesh_depth'),
    // Joining at the gateway from its last gw/status: seconds
    // left then (0 closed, -1 until closed), which window (local / remote).
    joiningLeftSec: integer('joining_left_sec'),
    joiningHow: text('joining_how'),
    // Its airtime profiles from the last gw/status that carried
    // them: AirtimeProfileReport[] (@opennrplus/shared); NULL until then.
    airtimeProfiles: jsonb('airtime_profiles'),
    // What it was built with from its last gw/settings:
    // GatewaySettingsReport (@opennrplus/shared); NULL until then.
    settings: jsonb('settings'),
    settingsAt: timestamp('settings_at', { withTimezone: true }),
    region: text('region'),
    sortOrder: integer('sort_order').notNull().default(0),
    // Its Long RD ID (the sink's) from the network counter, allocated when
    // it is added; it gets it in the NetworkConfig.
    longRdId: integer('long_rd_id'),
    // Its block of Long RD IDs for the nodes it admits
    // (gateways/join-network.ts): block b is b × 0x100 .. b × 0x100 + 0xFF.
    longRdBlock: integer('long_rd_block'),
    // Where it was last heard in the cloud's own network (a hello straight
    // from a private address); NULL: elsewhere. Its setup page is there.
    lanAddress: text('lan_address'),
    // This cloud's own address there (`192.168.1.10:3000`): the one that
    // gateway's setup page names when it asks whether to accept the cloud.
    cloudAddress: text('cloud_address'),
    // Added from the found list with nodes of its own: how many. It takes
    // this cloud only once somebody at the gateway accepted it (G1); NULL
    // as soon as it is heard, and for every other gateway.
    waitsWithNodes: integer('waits_with_nodes'),
    // Its key's fingerprint as shown when it was added (`3F9A-2C71-88B0-E4D2`).
    keyFingerprint: text('key_fingerprint'),
    status: text('status').notNull().default('active'),
    addedAt: timestamp('added_at', { withTimezone: true }),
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

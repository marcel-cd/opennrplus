// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  integer,
  pgTable,
  smallint,
  text,
  timestamp,
  uniqueIndex,
  uuid,
} from 'drizzle-orm/pg-core';
import { gateways } from './gateways.js';

// A node that joined. Inserted by the JRC on the commit of its claim
// (`code` = registry serial); the status columns follow its status reports.
export const devices = pgTable(
  'devices',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    code: text('code').notNull(),
    // Operator-chosen display name; `code` stays the identifier.
    name: text('name'),
    battery: integer('battery').notNull().default(0),
    signal: integer('signal').notNull().default(0),
    // From the node's info: the running image's version and
    // the source it was built from. NULL: not reported yet.
    firmware: text('firmware'),
    firmwareBuild: text('firmware_build'),
    // Copied from `node_registry` on commit; then the node's info.
    hwModel: smallint('hw_model'),
    lastSeenAt: timestamp('last_seen_at', { withTimezone: true }),
    // It said it restarts (an update taken into use): offline
    // from then until it is heard again (last_seen_at later than this).
    offlineSince: timestamp('offline_since', { withTimezone: true }),
    // The gateway its last report came through: commands and diagnostics go
    // that way. Not always the one that admitted it (a node moves, a
    // gateway is replaced).
    servedByGatewayId: uuid('served_by_gateway_id').references(() => gateways.id, {
      onDelete: 'set null',
    }),
    // Its last message's way, as the gateway told it (GatewayDeviceFrame
    // hop_count, mesh_delay_ms): the hops to the gateway and the time it
    // took, ms. NULL: the gateway did not say.
    lastHopCount: integer('last_hop_count'),
    lastDelayMs: integer('last_delay_ms'),
    // Node-reported `ts`; diverges from last_seen_at without a synced clock.
    reportedAt: timestamp('reported_at', { withTimezone: true }),
    // Adaptive TX power from the last status report (time series in
    // device_telemetry). NULL = never reported.
    txPowerToParentDbm: integer('tx_power_to_parent_dbm'),
    parentPathLossDb: integer('parent_path_loss_db'),
    ackBroadcastTxPowerDbm: integer('ack_broadcast_tx_power_dbm'),
    // The newest Key Index of the network's MAC keys the node holds, as its
    // gateway reported it (JoinNode CHANGE_KEYS).
    keyIndex: integer('key_index'),
    // The operator released the node. The row stays (its telemetry keeps
    // its device); a rejoin revives it.
    releasedAt: timestamp('released_at', { withTimezone: true }),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    codeUnique: uniqueIndex('devices_code').on(t.code),
  }),
);

export type DeviceRow = typeof devices.$inferSelect;

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { index, integer, pgTable, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { devices } from './devices.js';
import { gateways } from './gateways.js';

// Status-report time series (one row per report). The `devices` row holds
// the latest snapshot; this is the history for trends.
export const deviceTelemetry = pgTable(
  'device_telemetry',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    deviceId: uuid('device_id')
      .notNull()
      .references(() => devices.id, { onDelete: 'cascade' }),
    // Gateway the report came through. SET NULL keeps the history when a
    // gateway is removed.
    gatewayId: uuid('gateway_id').references(() => gateways.id, { onDelete: 'set null' }),
    battery: integer('battery').notNull(), // 0..100
    signal: integer('signal').notNull(), // 0..4
    firmware: text('firmware'),
    meshDepth: integer('mesh_depth'),
    txPowerToParentDbm: integer('tx_power_to_parent_dbm'),
    parentPathLossDb: integer('parent_path_loss_db'),
    ackBroadcastTxPowerDbm: integer('ack_broadcast_tx_power_dbm'),
    // Gateway-added link quality of the frame; NULL when the gateway omits it.
    rssiDbm: integer('rssi_dbm'),
    lqi: integer('lqi'),
    hopCount: integer('hop_count'),
    // How long the report was on its way to the gateway's radio, ms.
    delayMs: integer('delay_ms'),
    parentEui64: text('parent_eui64'), // upstream neighbour, colon-hex
    ts: timestamp('ts', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    byDeviceTs: index('device_telemetry_device_ts').on(t.deviceId, t.ts.desc()),
    byTs: index('device_telemetry_ts').on(t.ts.desc()),
  }),
);

export type DeviceTelemetryRow = typeof deviceTelemetry.$inferSelect;
export type DeviceTelemetryInsert = typeof deviceTelemetry.$inferInsert;

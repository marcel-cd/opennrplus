// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { boolean, index, integer, pgTable, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { devices } from './devices.js';
import { gateways } from './gateways.js';

/**
 * The demo node's sensor reports (OnrpSensorReport, plan 01 5.3 / 5.4), one
 * row each, in the node's units; NULL: not read. `ts` is the gateway's
 * time of the frame.
 */
export const sensorReadings = pgTable(
  'sensor_readings',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    deviceId: uuid('device_id')
      .notNull()
      .references(() => devices.id, { onDelete: 'cascade' }),
    gatewayId: uuid('gateway_id').references(() => gateways.id, { onDelete: 'set null' }),
    temperatureCc: integer('temperature_cc'), // 0.01 °C
    humidityCpct: integer('humidity_cpct'), // 0.01 %
    pressurePa: integer('pressure_pa'),
    gasOhm: integer('gas_ohm'),
    batteryMv: integer('battery_mv'),
    charging: boolean('charging'),
    nodeUptimeSec: integer('node_uptime_sec'),
    ts: timestamp('ts', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    byDeviceTs: index('sensor_readings_device_ts').on(t.deviceId, t.ts.desc()),
  }),
);

/** A button press or motion at a node (OnrpNodeEvent). */
export const nodeEvents = pgTable(
  'node_events',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    deviceId: uuid('device_id')
      .notNull()
      .references(() => devices.id, { onDelete: 'cascade' }),
    gatewayId: uuid('gateway_id').references(() => gateways.id, { onDelete: 'set null' }),
    kind: text('kind').notNull(), // button | motion
    nodeUptimeSec: integer('node_uptime_sec'),
    ts: timestamp('ts', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    byDeviceTs: index('node_events_device_ts').on(t.deviceId, t.ts.desc()),
  }),
);

export type SensorReadingRow = typeof sensorReadings.$inferSelect;
export type NodeEventRow = typeof nodeEvents.$inferSelect;

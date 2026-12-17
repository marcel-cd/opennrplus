// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  bigint,
  boolean,
  index,
  integer,
  pgTable,
  text,
  timestamp,
  uniqueIndex,
  uuid,
} from 'drizzle-orm/pg-core';
import { devices } from './devices.js';
import { gateways } from './gateways.js';

/**
 * The demo node's sensor reports (OnrpSensorReport), one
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
    // The node's events' outbox: events waiting for the
    // backend's confirmation, events a full ring dropped so far.
    outboxPending: integer('outbox_pending'),
    outboxLost: integer('outbox_lost'),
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
    // From the node's outbox (rule Q1): the ring's name (a
    // fixed32) and the event's number in it. The node repeats an event
    // until it got our confirmation; the unique index takes each once.
    outboxEpoch: bigint('outbox_epoch', { mode: 'number' }),
    outboxSeq: integer('outbox_seq'),
    // When it happened: the frame's time less the age the node gave.
    ts: timestamp('ts', { withTimezone: true }).notNull().defaultNow(),
    // False: the node gave no age (it restarted between the event and
    // sending it), so `ts` is when the event arrived.
    timeKnown: boolean('time_known').notNull().default(true),
  },
  (t) => ({
    byDeviceTs: index('node_events_device_ts').on(t.deviceId, t.ts.desc()),
    once: uniqueIndex('node_events_outbox_once').on(t.deviceId, t.outboxEpoch, t.outboxSeq),
  }),
);

export type SensorReadingRow = typeof sensorReadings.$inferSelect;
export type NodeEventRow = typeof nodeEvents.$inferSelect;

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  bigserial,
  boolean,
  index,
  integer,
  jsonb,
  pgTable,
  text,
  timestamp,
  uuid,
} from 'drizzle-orm/pg-core';
import { devices } from './devices.js';
import { gateways } from './gateways.js';

/**
 * Diagnostics on command (plan 01 6.2, proto/diagnostics_001.proto): one row
 * per section of a device's round, its fields as the proto names them
 * (camelCase JSON, zeros included); the counters always as totals (a node
 * sends their rise between full rounds, DiagTotals adds them up). A node's
 * row has its device; the radio's and the host's only the gateway. Kept 7
 * days (DiagnosticsStoreService).
 */
export const diagnostics = pgTable(
  'diagnostics',
  {
    id: bigserial('id', { mode: 'number' }).primaryKey(),
    // The gateway's time of the message.
    ts: timestamp('ts', { withTimezone: true }).notNull(),
    receivedAt: timestamp('received_at', { withTimezone: true }).notNull().defaultNow(),
    gatewayId: uuid('gateway_id').references(() => gateways.id, { onDelete: 'cascade' }),
    deviceId: uuid('device_id').references(() => devices.id, { onDelete: 'set null' }),
    source: text('source').$type<'node' | 'radio' | 'host'>().notNull(),
    seq: integer('seq').notNull(),
    section: text('section').notNull(),
    // Its round was full; else it brought only what changed (a node's).
    full: boolean('full').notNull().default(true),
    // Counters added up across a round that went missing: short of the
    // truth until the next full round.
    approx: boolean('approx').notNull().default(false),
    data: jsonb('data').$type<Record<string, unknown>>().notNull().default(sql`'{}'::jsonb`),
  },
  (t) => ({
    byReceived: index('diagnostics_received').on(t.receivedAt),
    byDevice: index('diagnostics_device_received').on(t.deviceId, t.receivedAt.desc()),
  }),
);

export type DiagnosticsRow = typeof diagnostics.$inferSelect;

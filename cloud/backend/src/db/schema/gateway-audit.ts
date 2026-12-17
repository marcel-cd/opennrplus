// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { index, jsonb, pgTable, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { gateways } from './gateways.js';

// Security-event log: connect / disconnect, spoof attempts, claim, enrol,
// release, node release / unprovision, gateway lifecycle frames.
export const gatewayAudit = pgTable(
  'gateway_audit',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    gatewayId: uuid('gateway_id').references(() => gateways.id, { onDelete: 'set null' }),
    event: text('event').notNull(),
    // `inet` round-trips as text in node-postgres; kept untyped.
    ip: text('ip'),
    certFp: text('cert_fp'),
    detail: jsonb('detail').notNull().default(sql`'{}'::jsonb`),
    ts: timestamp('ts', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    byGateway: index('gateway_audit_by_gateway').on(t.gatewayId, t.ts),
    byTs: index('gateway_audit_by_ts').on(t.ts),
  }),
);

export type GatewayAuditRow = typeof gatewayAudit.$inferSelect;

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  bigint,
  index,
  integer,
  pgTable,
  primaryKey,
  text,
  timestamp,
  uuid,
} from 'drizzle-orm/pg-core';
import { gateways } from './gateways.js';
import { bytea } from './network.js';

/**
 * The gateways' join logs (doc/architecture.org J3, plan 3.4b): each
 * decision of a gateway's join server, as the gateway reported it on
 * `tb/<gw>/gw/join`. A gateway sends its whole log again after each
 * connect; `(gateway_id, seq)` keeps each entry once.
 */
export const joinLog = pgTable(
  'join_log',
  {
    gatewayId: uuid('gateway_id')
      .notNull()
      .references(() => gateways.id, { onDelete: 'cascade' }),
    // The entry's number among all the gateway ever wrote.
    seq: bigint('seq', { mode: 'number' }).notNull(),
    // The gateway's time: unix seconds, or its uptime below 10^9.
    t: bigint('t', { mode: 'number' }).notNull(),
    event: text('event').notNull(),
    eui64: bytea('eui64'),
    detail: integer('detail').notNull().default(0),
    reason: text('reason'),
    // The window's events: local / remote (plan 3.4d2).
    how: text('how'),
    receivedAt: timestamp('received_at', { withTimezone: true }).notNull().default(sql`now()`),
  },
  (t) => ({
    pk: primaryKey({ columns: [t.gatewayId, t.seq] }),
    byReceived: index('join_log_by_received').on(t.receivedAt),
    byEui64: index('join_log_by_eui64').on(t.eui64),
  }),
);

export type JoinLogRow = typeof joinLog.$inferSelect;

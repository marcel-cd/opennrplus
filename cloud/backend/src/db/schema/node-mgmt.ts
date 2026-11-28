// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  integer,
  pgEnum,
  pgTable,
  smallint,
  text,
  timestamp,
  uniqueIndex,
  uuid,
} from 'drizzle-orm/pg-core';
import { users } from './auth.js';
import { nodeRegistry } from './node-registry.js';

// Wire `type` of a cloud-initiated CoJP management request
// (proto/docs/cojp-mgmt.md).
export const NODE_MGMT_UNPROVISION = 1;

// pending: not answered yet (re-sent whenever the node is next seen).
// acked: 2.04, or the node already rejoined as a pledge.
// rejected: 4.00 / 5.01 — the node can't do it; the operator steps in.
export const nodeMgmtStatus = pgEnum('node_mgmt_status', ['pending', 'acked', 'rejected']);

export const nodeMgmtCommands = pgTable(
  'node_mgmt_commands',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    serial: text('serial')
      .notNull()
      .references(() => nodeRegistry.serial, { onDelete: 'cascade' }),
    type: smallint('type').notNull(),
    reason: text('reason'),
    // The node's short address when released. Retired, but the node uses it
    // until it unprovisions, so the roster keeps mapping it.
    shortAddr: integer('short_addr'),
    status: nodeMgmtStatus('status').notNull().default('pending'),
    attempts: integer('attempts').notNull().default(0),
    // Inner CoAP code of the final answer; NULL when closed by a rejoin.
    resultCode: smallint('result_code'),
    createdByUserId: uuid('created_by_user_id').references(() => users.id, {
      onDelete: 'set null',
    }),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    lastSentAt: timestamp('last_sent_at', { withTimezone: true }),
    completedAt: timestamp('completed_at', { withTimezone: true }),
  },
  (t) => ({
    onePendingPerNode: uniqueIndex('node_mgmt_one_pending')
      .on(t.serial)
      .where(sql`${t.status} = 'pending'`),
  }),
);

export type NodeMgmtCommandRow = typeof nodeMgmtCommands.$inferSelect;

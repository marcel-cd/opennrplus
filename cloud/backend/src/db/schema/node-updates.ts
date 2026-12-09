// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { boolean, integer, pgTable, smallint, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { devices } from './devices.js';

/**
 * Each node's last word on the software update (plan 7.1c,
 * NodeUpdateReport): its state in the process the gateways' CDD names.
 * One row per node; a new process overwrites it.
 */
export const nodeUpdates = pgTable('node_updates', {
  deviceId: uuid('device_id')
    .primaryKey()
    .references(() => devices.id, { onDelete: 'cascade' }),
  processId: integer('process_id').notNull(),
  imageId: integer('image_id').notNull(),
  // receiving, waiting, has_file, installing, failed, not_in
  state: text('state').notNull(),
  percent: smallint('percent').notNull().default(0),
  // Its model's file; false: a router keeps it for its children.
  forThisNode: boolean('for_this_node').notNull(),
  reason: text('reason'),
  at: timestamp('at', { withTimezone: true }).notNull().defaultNow(),
});

export type NodeUpdateRow = typeof nodeUpdates.$inferSelect;

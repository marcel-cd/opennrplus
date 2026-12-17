// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { boolean, integer, pgTable, smallint, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { devices } from './devices.js';

/**
 * Each node's last word on the software update
 * (NodeUpdateReport): its state in the process the gateways' CDD names.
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
  // Its own file; false: a router keeps it for its children.
  forThisNode: boolean('for_this_node').notNull(),
  // The file's header is read: forThisNode says whose the file is. False
  // before it, and from a node whose firmware does not say it.
  headerRead: boolean('header_read').notNull().default(false),
  reason: text('reason'),
  at: timestamp('at', { withTimezone: true }).notNull().defaultNow(),
});

export type NodeUpdateRow = typeof nodeUpdates.$inferSelect;

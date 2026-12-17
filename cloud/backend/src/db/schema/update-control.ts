// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { boolean, integer, jsonb, pgTable, smallint, timestamp, uuid } from 'drizzle-orm/pg-core';
import { firmwareImages } from './firmware-images.js';

/**
 * The network's node update (TS 103 874-4 Annex A): one row, the
 * OTA Control Element every gateway puts into its CDD. A new file is a new
 * OTA Process ID (0..255, impl.). The network carries one file at a time:
 * the files for further hardware models wait in `queue`.
 */
export const updateControl = pgTable('update_control', {
  id: smallint('id').primaryKey().default(1),
  firmwareId: uuid('firmware_id').references(() => firmwareImages.id, { onDelete: 'set null' }),
  processId: integer('process_id').notNull().default(0),
  // 0 none, 1 distribute, 2 distribute and take into use.
  action: smallint('action').notNull().default(0),
  // The update files (firmware_images.id) that follow the current one, in order.
  queue: jsonb('queue').$type<string[]>().notNull().default(sql`'[]'::jsonb`),
  // The operator installed once: the files that follow install without asking.
  autoInstall: boolean('auto_install').notNull().default(false),
  updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
});

export type UpdateControlRow = typeof updateControl.$inferSelect;

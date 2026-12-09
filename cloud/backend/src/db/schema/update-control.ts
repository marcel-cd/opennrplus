// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { integer, pgTable, smallint, timestamp, uuid } from 'drizzle-orm/pg-core';
import { firmwareImages } from './firmware-images.js';

/**
 * The network's node update (plan 7.1c, TS 103 874-4 Annex A): one row, the
 * OTA Control Element every gateway puts into its CDD. A new file is a new
 * OTA Process ID (0..255, impl.).
 */
export const updateControl = pgTable('update_control', {
  id: smallint('id').primaryKey().default(1),
  firmwareId: uuid('firmware_id').references(() => firmwareImages.id, { onDelete: 'set null' }),
  processId: integer('process_id').notNull().default(0),
  // 0 none, 1 distribute, 2 distribute and take into use, 3 ... after the delay.
  action: smallint('action').notNull().default(0),
  // 1 minutes, 2 hours, 3 days; 0..63 of them (action 3).
  delayUnit: smallint('delay_unit').notNull().default(0),
  delay: smallint('delay').notNull().default(0),
  updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
});

export type UpdateControlRow = typeof updateControl.$inferSelect;

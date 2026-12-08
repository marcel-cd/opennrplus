// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { integer, pgTable, smallint, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { bytea } from './network.js';

/**
 * Node update files the operator uploaded (plan 7.1d, doc/node/update.org):
 * TS 103 874-4's OTA file, its image compressed and encrypted under the
 * product's key, and what it says in clear. An image is known by its hash
 * (MCUboot's SHA-256): the same one is not kept twice. The bytes are here,
 * not in a file store: a few files of under 1 MB each.
 */
export const firmwareImages = pgTable('firmware_images', {
  id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
  // The hardware model it is built for (hw-models.ts).
  hwModel: smallint('hw_model').notNull(),
  // major.minor.revision+build of the MCUboot image inside.
  version: text('version').notNull(),
  // The file's length, and the MCUboot image's unpacked.
  size: integer('size').notNull(),
  imageLength: integer('image_length').notNull(),
  imageHash: bytea('image_hash').notNull().unique(),
  // OTA Software Image ID: CRC-16 of the software image file (TS 103 874-4 4.2).
  imageId: integer('image_id').notNull(),
  // The product's UUID (the file header's Vendor ID).
  vendor: text('vendor').notNull(),
  // The operator's words for it, e.g. what changed.
  note: text('note'),
  data: bytea('data').notNull(),
  uploadedAt: timestamp('uploaded_at', { withTimezone: true }).notNull().defaultNow(),
});

export type FirmwareImageRow = typeof firmwareImages.$inferSelect;

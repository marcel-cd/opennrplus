// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { integer, pgTable, smallint, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { bytea } from './network.js';

/**
 * Node firmware the operator uploaded (plan 7.1d, doc/node/update.org): a
 * signed MCUboot image and what it says of itself. An image is known by
 * its hash (MCUboot's SHA-256 over header, image and protected TLVs): the
 * same one is not kept twice. The bytes are here, not in a file store: a
 * few images of under 1 MB each.
 */
export const firmwareImages = pgTable('firmware_images', {
  id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
  // The hardware model it is built for (hw-models.ts), from TLV 0xa0.
  hwModel: smallint('hw_model').notNull(),
  // major.minor.revision+build from the image header.
  version: text('version').notNull(),
  // The file's length.
  size: integer('size').notNull(),
  imageHash: bytea('image_hash').notNull().unique(),
  // SHA-256 of the public key it was signed with.
  keyHash: bytea('key_hash'),
  // The operator's words for it, e.g. what changed.
  note: text('note'),
  data: bytea('data').notNull(),
  uploadedAt: timestamp('uploaded_at', { withTimezone: true }).notNull().defaultNow(),
});

export type FirmwareImageRow = typeof firmwareImages.$inferSelect;

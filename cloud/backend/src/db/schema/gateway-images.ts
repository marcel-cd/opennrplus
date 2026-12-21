// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { integer, pgTable, text, timestamp, uuid } from 'drizzle-orm/pg-core';
import { bytea } from './network.js';

/**
 * Gateway images the operator uploaded (rule U1, doc/gateway/update.org):
 * the host's ESP-IDF application image with the radio's image inside,
 * and what its application description says. A file is known by its
 * SHA-256: the same one is not kept twice. The bytes are here, not in a
 * file store: a few files of at most 1.5 MB.
 */
export const gatewayImages = pgTable('gateway_images', {
  id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
  // esp_app_desc_t.version and .project_name.
  version: text('version').notNull(),
  project: text('project').notNull(),
  // The chip it is for: esp_image_header_t.chip_id (ESP_CHIPS, shared).
  chipId: integer('chip_id').notNull(),
  size: integer('size').notNull(),
  // SHA-256 of the whole file.
  sha256: bytea('sha256').notNull().unique(),
  data: bytea('data').notNull(),
  uploadedAt: timestamp('uploaded_at', { withTimezone: true }).notNull().defaultNow(),
});

export type GatewayImageRow = typeof gatewayImages.$inferSelect;

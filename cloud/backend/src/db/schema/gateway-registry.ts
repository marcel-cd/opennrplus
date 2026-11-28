// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { index, pgTable, smallint, text, timestamp } from 'drizzle-orm/pg-core';

/**
 * Registered gateways: the (serial, claim_token_hash) pair the gateway
 * presents at claim and enrol. A claim inserts into `gateways`; a release
 * deletes from `gateways` and leaves this row, so the gateway can be
 * claimed again. `disabled_at` blocks claim and enrol for a serial (lost,
 * stolen, RMA).
 */
export const gatewayRegistry = pgTable(
  'gateway_registry',
  {
    serial: text('serial').primaryKey(),
    claimTokenHash: text('claim_token_hash').notNull(),
    manufacturedAt: timestamp('manufactured_at', { withTimezone: true })
      .notNull()
      .default(sql`now()`),
    hardwareRev: text('hardware_rev'),
    // Hardware-variant code (hw-models.ts); `hardwareRev` is free-form.
    hwModel: smallint('hw_model'),
    batchId: text('batch_id'),
    notes: text('notes'),
    disabledAt: timestamp('disabled_at', { withTimezone: true }),
    disabledReason: text('disabled_reason'),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().default(sql`now()`),
  },
  (t) => ({
    byDisabled: index('gateway_registry_disabled').on(t.disabledAt),
  }),
);

export type GatewayRegistryRow = typeof gatewayRegistry.$inferSelect;

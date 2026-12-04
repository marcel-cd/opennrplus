// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  boolean,
  check,
  index,
  integer,
  pgEnum,
  pgTable,
  smallint,
  text,
  timestamp,
  uniqueIndex,
  uuid,
} from 'drizzle-orm/pg-core';
import { gateways } from './gateways.js';
import { bytea } from './network.js';

/**
 * A node's state in the network (doc/architecture.org J2). The join runs at
 * the gateways' join servers; this is the cloud's policy and record.
 *
 * - unclaimed:     registered by the lab tool (Known), not joined yet, or
 *                  released.
 * - pending_admin: asked to join through a gateway (Remote); the operator's
 *                  approve sets `admin_approved`, the gateway admits it.
 * - committed:     joined; a gateway admitted it.
 * - blocked:       rejected by the operator.
 */
export const nodeClaimState = pgEnum('node_claim_state', [
  'unclaimed',
  'pending_admin',
  'committed',
  'blocked',
]);

export const nodeRegistry = pgTable(
  'node_registry',
  {
    // Identity EUI-64: the node's name to the join server and in the topics.
    eui64: bytea('eui64').primaryKey(),
    // Serial as printed on the node, from the lab tool; none for a node
    // that joined without a lab registration.
    serial: text('serial'),
    hwModel: smallint('hw_model'),
    // The node's P-256 public key x || y, 64 bytes (K1): its EDHOC credential,
    // registered by the lab tool for a Known node, else learnt at the join.
    publicKey: bytea('public_key'),
    claimState: nodeClaimState('claim_state').notNull().default('unclaimed'),
    claimStateChangedAt: timestamp('claim_state_changed_at', { withTimezone: true })
      .notNull()
      .defaultNow(),
    // Set by the operator's approve; the gateways learn it (plan 3.4d).
    adminApproved: boolean('admin_approved').notNull().default(false),
    blockedReason: text('blocked_reason'),
    // Long RD ID the admitting gateway gave (0x0001..0xEFFF). NULL until
    // it joined; NULL again (retired) on release.
    longRdId: integer('long_rd_id'),
    // The gateway's report of the join (plan 3.4b): how (local / remote /
    // known), which gateway, when.
    admittedHow: text('admitted_how'),
    admittedByGatewayId: uuid('admitted_by_gateway_id').references(() => gateways.id, {
      onDelete: 'set null',
    }),
    admittedAt: timestamp('admitted_at', { withTimezone: true }),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    serialUnique: uniqueIndex('node_registry_serial_unique')
      .on(t.serial)
      .where(sql`${t.serial} IS NOT NULL`),
    byState: index('node_registry_state').on(t.claimState),
    byHwModel: index('node_registry_hw_model').on(t.hwModel),
    longRdIdUnique: uniqueIndex('node_registry_long_rd_id')
      .on(t.longRdId)
      .where(sql`${t.longRdId} IS NOT NULL`),
    longRdIdRange: check('node_registry_long_rd_id_range', sql`${t.longRdId} BETWEEN 1 AND 61439`),
    hwModelRange: check('node_registry_hw_model_range', sql`${t.hwModel} BETWEEN 0 AND 255`),
  }),
);

export type NodeRegistryRow = typeof nodeRegistry.$inferSelect;
export type NodeRegistryInsert = typeof nodeRegistry.$inferInsert;

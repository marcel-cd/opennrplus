// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  bigint,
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
} from 'drizzle-orm/pg-core';
import { bytea } from './network.js';

/**
 * RFC 9031 CoJP claim state.
 *
 * - unclaimed:     registered by the lab tool, no Join_Request seen yet (or
 *                  released).
 * - pending_admin: first Join_Request seen; `admin_approved` flips on the
 *                  operator's approve, the next poll commits.
 * - committed:     the node got its Join_Response; re-polls replay it.
 * - blocked:       rejected by the operator; needs intervention.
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
    // Serial as printed on the node; the lab tool is the only writer.
    serial: text('serial').primaryKey(),
    // Identity EUI-64: OSCORE ID Context and the MQTT topic segment.
    eui64: bytea('eui64').notNull(),
    hwModel: smallint('hw_model'),
    // Raw P-256 public key X || Y, 64 bytes. Not used by the join; kept for
    // image-signature checks later.
    factoryPubkey: bytea('factory_pubkey').notNull(),
    // 32-byte OSCORE Master Secret (RFC 8613 §3.1) burned at lab flashing.
    pskJrc: bytea('psk_jrc'),
    // Replay window of the node's requests (RFC 8613 §7.4): highest SSN
    // seen plus a 64-bit bitmap below it, big-endian.
    oscoreReplayHighWater: bigint('oscore_replay_high_water', { mode: 'number' })
      .notNull()
      .default(0),
    oscoreReplayBitmap: bytea('oscore_replay_bitmap')
      .notNull()
      .default(sql`'\\x0000000000000000'::bytea`),
    // Cloud Sender Sequence Number. Persisted: a PIV reused after a restart
    // would reuse an AES-CCM nonce.
    cloudOscoreSsn: bigint('cloud_oscore_ssn', { mode: 'number' }).notNull().default(0),
    claimState: nodeClaimState('claim_state').notNull().default('unclaimed'),
    claimStateChangedAt: timestamp('claim_state_changed_at', { withTimezone: true })
      .notNull()
      .defaultNow(),
    // Set by the operator's approve; read by the next Join_Request.
    adminApproved: boolean('admin_approved').notNull().default(false),
    blockedReason: text('blocked_reason'),
    // Short address from the network counter (0x0001..0xEFFF), sent in the
    // Join_Response. NULL until the first commit; NULL again (retired) on
    // release.
    shortAddr: integer('short_addr'),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => ({
    eui64Unique: uniqueIndex('node_registry_eui64_unique').on(t.eui64),
    byState: index('node_registry_state').on(t.claimState),
    byHwModel: index('node_registry_hw_model').on(t.hwModel),
    shortAddrUnique: uniqueIndex('node_registry_short_addr')
      .on(t.shortAddr)
      .where(sql`${t.shortAddr} IS NOT NULL`),
    shortAddrRange: check(
      'node_registry_short_addr_range',
      sql`${t.shortAddr} BETWEEN 1 AND 61439`,
    ),
    hwModelRange: check('node_registry_hw_model_range', sql`${t.hwModel} BETWEEN 0 AND 255`),
  }),
);

export type NodeRegistryRow = typeof nodeRegistry.$inferSelect;
export type NodeRegistryInsert = typeof nodeRegistry.$inferInsert;

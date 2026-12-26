// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import {
  bigint,
  customType,
  integer,
  pgTable,
  smallint,
  text,
  timestamp,
  uniqueIndex,
  uuid,
} from 'drizzle-orm/pg-core';
import { gateways } from './gateways.js';

const bytea = customType<{ data: Buffer }>({ dataType: () => 'bytea' });

/**
 * Gateways that said hello and have no certificate from this cloud yet
 * (rule G1): one row per public key. `pending` until an
 * operator adds it (`added`, with the gateway it became) or hides it
 * (`ignored`, shown again after a day). `replaced`: a new board took its
 * gateway's place and the network named in `replaced_network_id`; a
 * hello that still names that network is told so (REPLACED), one with
 * another network makes it `pending` again.
 */
export const gatewayRequests = pgTable(
  'gateway_requests',
  {
    id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
    // SHA-256 of its public key (SubjectPublicKeyInfo, DER), hex.
    fingerprint: text('fingerprint').notNull(),
    csrDer: bytea('csr_der').notNull(),
    hwModel: smallint('hw_model'),
    firmware: text('firmware'),
    remoteIp: text('remote_ip'),
    // This cloud's own end of that connection, `address:port`.
    cloudAddress: text('cloud_address'),
    // The network it runs, from its hello (J3): its Network ID and how many
    // nodes it admitted; NULL: its hello did not say.
    networkId: bigint('network_id', { mode: 'number' }),
    networkNodes: integer('network_nodes'),
    state: text('state').notNull().default('pending'),
    gatewayId: uuid('gateway_id').references(() => gateways.id, { onDelete: 'cascade' }),
    // `replaced`: the Network ID the new board took (J3, G1); NULL otherwise.
    replacedNetworkId: bigint('replaced_network_id', { mode: 'number' }),
    firstSeenAt: timestamp('first_seen_at', { withTimezone: true }).notNull().defaultNow(),
    lastSeenAt: timestamp('last_seen_at', { withTimezone: true }).notNull().defaultNow(),
    decidedAt: timestamp('decided_at', { withTimezone: true }),
  },
  (t) => ({
    fingerprintUnique: uniqueIndex('gateway_requests_fingerprint').on(t.fingerprint),
  }),
);

/**
 * One-time pairing codes of "Add a gateway" (15 minutes): only the hash
 * is kept. What the operator chose with it — the new gateway's code and
 * name, or the gateway it replaces — is applied when the code is used.
 */
export const gatewayPairingCodes = pgTable('gateway_pairing_codes', {
  id: uuid('id').primaryKey().default(sql`gen_random_uuid()`),
  codeHash: text('code_hash').notNull(),
  code: text('gateway_code'),
  name: text('name'),
  replacesId: uuid('replaces_id').references(() => gateways.id, { onDelete: 'cascade' }),
  createdBy: uuid('created_by'),
  createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
  expiresAt: timestamp('expires_at', { withTimezone: true }).notNull(),
  usedAt: timestamp('used_at', { withTimezone: true }),
});

export type GatewayRequestRow = typeof gatewayRequests.$inferSelect;

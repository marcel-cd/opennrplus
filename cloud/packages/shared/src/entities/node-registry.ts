// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { KnownHwModelCode, KnownNodeHwModelCode } from './hw-models.js';
import { DeviceCode, Eui64Hex } from './ids.js';
import { JoinHow } from './join-log.js';

/**
 * Lab-line registration of a Known node (doc/architecture.org J2), sent by
 * the lab tool to `POST /api/admin/registry/nodes` (bearer
 * `PLATFORM_ADMIN_TOKEN`): its public key, read from the node (`id pub`).
 * No secret — the node made its key pair itself (K1).
 */
export const RegisterNodeInput = z.object({
  // As printed on the node and stored in it (`id serial`): the devices code.
  serial: DeviceCode,
  // Identity EUI-64: the node's name to the join server and in the topics.
  eui64: Eui64Hex,
  // P-256 public key x || y, 64 bytes as 128 lowercase hex chars.
  publicKeyHex: z.string().regex(/^[0-9a-f]{128}$/, '128 lowercase hex chars (x || y)'),
  hwModel: KnownNodeHwModelCode,
});
export type RegisterNodeInput = z.infer<typeof RegisterNodeInput>;

export const NodeClaimState = z.enum(['unclaimed', 'pending_admin', 'committed', 'blocked']);
export type NodeClaimState = z.infer<typeof NodeClaimState>;

/** Public view of a `node_registry` row (keyed by EUI-64). */
export const NodeRegistryEntry = z.object({
  // Null for a node that joined without a lab registration.
  serial: z.string().nullable(),
  eui64: z.string(),
  // P-256 x || y as 128 hex chars; null for a node registered without one.
  publicKeyHex: z.string().nullable(),
  // First 16 octets of SHA-256(x || y) as 32 hex chars: what the node shows
  // (`id`) and the operator compares. Null without a key.
  keyFingerprint: z.string().nullable(),
  claimState: NodeClaimState,
  adminApproved: z.boolean(),
  hwModel: KnownHwModelCode.nullable(),
  // Given by the gateway's join server (0x0001-0xEFFF); null before.
  longRdId: z.number().int().nullable(),
  // The gateway's report of the join (plan 3.4b); null before.
  admittedHow: JoinHow.nullable(),
  admittedBy: z.string().nullable(), // the gateway's code
  admittedAt: z.coerce.date().nullable(),
  createdAt: z.coerce.date(),
});
export type NodeRegistryEntry = z.infer<typeof NodeRegistryEntry>;

/** A join waiting for the operator (`pending_admin`) or refused (`blocked`). */
export const PendingClaim = z.object({
  serial: z.string().nullable(),
  eui64: Eui64Hex,
  claimState: NodeClaimState,
  adminApproved: z.boolean(),
  blockedReason: z.string().nullable(),
  changedAt: z.coerce.date(),
  // The key it asked with (plan 3.4d2): compare with the node's label
  // before approving; null if none is known.
  keyFingerprint: z.string().nullable(),
  // The hardware model it named when it asked (hw-models.ts); null: none.
  hwModel: z.number().int().min(0).max(255).nullable(),
  // The code of the gateway it asked at last (the newest `pending` entry of
  // the gateways' join logs); null: no such entry.
  gatewayCode: z.string().nullable(),
});
export type PendingClaim = z.infer<typeof PendingClaim>;

export const RejectClaimInput = z.object({
  reason: z.string().min(1).max(120),
});
export type RejectClaimInput = z.infer<typeof RejectClaimInput>;

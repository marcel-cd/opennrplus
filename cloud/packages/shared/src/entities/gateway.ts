// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { KnownGatewayHwModelCode, KnownHwModelCode } from './hw-models.js';
import { GatewayCode, GatewayId } from './ids.js';
import { JoinHow } from './join-log.js';

export const GatewayStatus = z.enum(['claimed', 'active', 'revoked', 'expired']);
export type GatewayStatus = z.infer<typeof GatewayStatus>;

export const Gateway = z.object({
  id: GatewayId,
  code: GatewayCode,
  name: z.string().max(120).nullable(),
  description: z.string().max(4000).nullable(),
  color: z
    .string()
    .regex(/^#[0-9a-fA-F]{6}$/)
    .default('#1d6fb5'),
  // Cloud wall-clock of the last gw/status (drives online / offline).
  lastSeenAt: z.coerce.date().nullable(),
  // Gateway-reported `ts` of that frame, for clock-skew checks.
  reportedAt: z.coerce.date().nullable(),
  firmware: z.string().nullable(),
  uptimeSec: z.number().int().nonnegative().nullable(),
  nodeCount: z.number().int().nonnegative().nullable(),
  meshDepth: z.number().int().min(0).max(16).nullable(),
  // Joining at the gateway, from its last gw/status (plan 3.4d2): seconds
  // left then (0 closed, -1 until closed) and which window.
  joiningLeftSec: z.number().int().min(-1).nullable(),
  joiningHow: JoinHow.nullable(),
  region: z.string().nullable(),
  sortOrder: z.number().int().nonnegative().default(0),
  // What the gateway proves with its X.509 cert; `code` is the topic name.
  serial: z.string().nullable(),
  status: GatewayStatus.default('claimed'),
  claimedAt: z.coerce.date().nullable(),
  enrolledAt: z.coerce.date().nullable(),
  revokedAt: z.coerce.date().nullable(),
  certSerial: z.string().nullable(),
  certFingerprint: z.string().nullable(),
  certExpiresAt: z.coerce.date().nullable(),
  createdAt: z.coerce.date(),
  updatedAt: z.coerce.date(),
});
export type Gateway = z.infer<typeof Gateway>;

// Unauthenticated enrol handshake (proto/cloud-enrol_001.proto). These
// validate the *decoded* protobuf before it reaches the service.
export const EnrolGatewayInput = z.object({
  serial: z.string().min(3).max(24),
  claimToken: z.string().min(8).max(32),
  // DER PKCS#10 CSR; an EC P-256 CSR with one CN is ~110 bytes.
  csrDer: z.instanceof(Uint8Array).refine((b) => b.length >= 64 && b.length <= 256, {
    message: 'csr_der must be 64..256 bytes',
  }),
});
export type EnrolGatewayInput = z.infer<typeof EnrolGatewayInput>;

export const EnrolGatewayResult = z.object({
  certDer: z.instanceof(Uint8Array),
  chainCertsDer: z.array(z.instanceof(Uint8Array)),
  brokerHost: z.string(),
  brokerPort: z.number().int().positive(),
  validUntilUnix: z.number().int().nonnegative(),
  // The network the gateway joins (doc/cloud/cojp.org). Absent until the
  // network keys exist; every sub-field set when present.
  network: z
    .object({
      // The 32-bit DECT NR+ Network ID: neither 24 MSB nor 8 LSB zero.
      networkId: z
        .number()
        .int()
        .min(0x100)
        .max(0xffffffff)
        .refine((n) => (n & 0xff) !== 0, { message: 'Network ID: 8 LSB must not be 0' }),
      macIntegrityKey: z.instanceof(Uint8Array).refine((b) => b.length === 16, {
        message: 'MAC integrity key must be 16 bytes',
      }),
      macCipherKey: z.instanceof(Uint8Array).refine((b) => b.length === 16, {
        message: 'MAC cipher key must be 16 bytes',
      }),
      gatewayLongRdId: z.number().int().min(1).max(0xefff).nullable(),
    })
    .optional(),
});
export type EnrolGatewayResult = z.infer<typeof EnrolGatewayResult>;

export const GatewayAuditEvent = z.enum([
  'claimed',
  'enrolled',
  'connected',
  'disconnected',
  // Heartbeat liveness: a gw/status after more than
  // GATEWAY_ONLINE_THRESHOLD_MS of silence records `online`; the sweep
  // records `offline`.
  'online',
  'offline',
  // Gateway-published lifecycle frames on `tb/<gw>/gw/event`.
  'boot',
  'ota_progress',
  'error',
  'spoof_attempt',
  // The operator removed the gateway; its cert is revoked, the registry
  // entry stays so the same claim token works again.
  'released',
  'revoked',
  'cert_renewed',
  'ota_verify_failed',
  // gw/status hw_model disagrees with the registered model.
  'hw_model_mismatch',
  // The operator released a node ("Delete device"); `detail.serial` names it.
  'node_released',
  // Cloud → node UNPROVISION over end-to-end OSCORE: first send, the node's
  // 2.04 (or its rejoin as a pledge), 4.00 / 5.01.
  'node_unprovision_sent',
  'node_unprovision_acked',
  'node_unprovision_rejected',
  // The operator opened joining at the gateway or closed it (plan 3.4d2);
  // `detail.seconds`: how long, null until closed.
  'joining_opened',
  'joining_closed',
  // The operator sent a node a command (plan 5.3): `detail.command`, e.g. led.
  'node_command',
  // The network's MAC keys change (plan 5.5, K2): `detail.phase` handing_out /
  // grace / done, `detail.keyIndex`, the reason and the operator.
  'network_rekey',
  // The operator changed the network configuration (plan 3.3): `detail.change`.
  'network_config_changed',
  // The operator turned diagnostics on or off (plan 6.3b): `detail.intervalS`.
  'diagnostics_started',
  'diagnostics_stopped',
  // The operator registered a node's public key (plan 6.3c, J2 Known):
  // `detail.serial`, `detail.eui64`.
  'node_registered',
]);
export type GatewayAuditEvent = z.infer<typeof GatewayAuditEvent>;

/**
 * Gateways send `gw/status` every ~60 s; two missed heartbeats before
 * offline so one dropped frame doesn't flap the state. Used by the backend
 * sweep and the UI badge.
 */
export const GATEWAY_ONLINE_THRESHOLD_MS = 130_000;

export const GatewayAudit = z.object({
  id: z.string().uuid(),
  gatewayId: GatewayId.nullable(),
  event: GatewayAuditEvent,
  ip: z.string().nullable(),
  certFp: z.string().nullable(),
  detail: z.record(z.string(), z.unknown()),
  ts: z.coerce.date(),
});
export type GatewayAudit = z.infer<typeof GatewayAudit>;

/** Operator claim: serial + claim token from the gateway's sticker / console. */
export const ClaimGatewayInput = z.object({
  serial: z.string().min(3).max(120),
  claimToken: z.string().min(8).max(128),
  code: GatewayCode.optional(),
  name: z.string().min(1).max(120).optional(),
  description: z.string().max(4000).optional(),
  color: z
    .string()
    .regex(/^#[0-9a-fA-F]{6}$/)
    .optional(),
});
export type ClaimGatewayInput = z.infer<typeof ClaimGatewayInput>;

/** One `gateway_registry` row: serial + SHA-256 of its claim token. */
export const GatewayRegistry = z.object({
  serial: z.string().min(3).max(120),
  claimTokenHash: z.string().regex(/^[a-f0-9]{64}$/),
  manufacturedAt: z.coerce.date(),
  hardwareRev: z.string().max(120).nullable(),
  hwModel: KnownHwModelCode.nullable(),
  batchId: z.string().max(120).nullable(),
  notes: z.string().max(4000).nullable(),
  disabledAt: z.coerce.date().nullable(),
  disabledReason: z.string().max(500).nullable(),
  createdAt: z.coerce.date(),
});
export type GatewayRegistry = z.infer<typeof GatewayRegistry>;

/** Registry entry input; the cloud stores only the token's hash. */
export const RegisterGatewayInput = z.object({
  serial: z.string().min(3).max(120),
  claimToken: z.string().min(8).max(128),
  hardwareRev: z.string().max(120).optional(),
  hwModel: KnownGatewayHwModelCode.optional(),
  batchId: z.string().max(120).optional(),
  notes: z.string().max(4000).optional(),
});
export type RegisterGatewayInput = z.infer<typeof RegisterGatewayInput>;

export const DisableGatewayInput = z.object({
  reason: z.string().min(1).max(500),
});
export type DisableGatewayInput = z.infer<typeof DisableGatewayInput>;

export const UpdateGatewayInput = z.object({
  name: z.string().min(1).max(120).nullable().optional(),
  description: z.string().max(4000).nullable().optional(),
  color: z
    .string()
    .regex(/^#[0-9a-fA-F]{6}$/)
    .optional(),
});
export type UpdateGatewayInput = z.infer<typeof UpdateGatewayInput>;

export const ReorderGatewaysInput = z.object({
  ids: z.array(GatewayId).min(1),
});
export type ReorderGatewaysInput = z.infer<typeof ReorderGatewaysInput>;

/**
 * The operator opens joining at a gateway, or at every gateway (plan
 * 3.4d2, doc/architecture.org J2 Remote): for `seconds`, or until closed
 * (null). An unknown node then waits as pending until approved.
 */
export const OpenJoiningInput = z.object({
  seconds: z.number().int().min(60).max(28_800).nullable(),
});
export type OpenJoiningInput = z.infer<typeof OpenJoiningInput>;

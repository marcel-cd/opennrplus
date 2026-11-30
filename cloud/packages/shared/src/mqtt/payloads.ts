// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { KnownHwModelCode } from '../entities/hw-models.js';
import { DeviceCode, Eui64Hex, GatewayCode } from '../entities/ids.js';

// Shapes the ingress validates after `decodeProtobufUplink`. The wire is
// the protobuf in proto/cloud-uplink_001.proto.

// === Uplink (gateway -> cloud) ===

// Build identifier reported by firmware: semver for releases, `git describe`
// output for dev builds. Displayed and audited, never parsed.
const FirmwareString = z
  .string()
  .min(1)
  .max(64)
  .regex(/^[A-Za-z0-9._+-]+$/);

export const GatewayStatusUplink = z.object({
  ts: z.coerce.date(),
  gatewayCode: GatewayCode,
  firmware: FirmwareString,
  uptimeSec: z.number().int().nonnegative(),
  nodeCount: z.number().int().nonnegative(),
  meshDepth: z.number().int().min(0).max(16),
  region: z.string().optional(),
  // Compiled-in hardware-model code; 0 = unset.
  hwModel: z.number().int().min(0).max(255).default(0),
});
export type GatewayStatusUplink = z.infer<typeof GatewayStatusUplink>;

// Gateway-level lifecycle event on `tb/<gw>/gw/event`, routed into
// `gateway_audit`.
export const GatewayEventType = z.enum(['boot', 'ota_progress', 'error']);
export type GatewayEventType = z.infer<typeof GatewayEventType>;

export const GatewayEventUplink = z.object({
  ts: z.coerce.date(),
  type: GatewayEventType,
  // Free-form; for `boot` the firmware sends `{ firmware, reason }`.
  payload: z.record(z.string(), z.unknown()).optional(),
});
export type GatewayEventUplink = z.infer<typeof GatewayEventUplink>;

// Node status report. The device is identified by the topic EUI; a
// `deviceCode` in the payload is a breadcrumb only.
export const DeviceStatusUplink = z.object({
  ts: z.coerce.date(),
  deviceCode: z.string().optional(),
  battery: z.number().int().min(0).max(100),
  signal: z.number().int().min(0).max(4),
  // Missing = not reported (proto3 empty string): a node whose report
  // fills one uplink leaves it out; the device keeps the last known one.
  firmware: FirmwareString.optional(),
  meshDepth: z.number().int().min(0).max(16).optional(),
  // Adaptive TX power toward the parent and of ACKs / broadcasts (dBm),
  // path loss to the parent (dB). proto3 sends 0 as nothing, so absent = 0.
  txPowerToParentDbm: z.number().int().min(-128).max(127).default(0),
  parentPathLossDb: z.number().int().min(0).max(255).default(0),
  ackBroadcastTxPowerDbm: z.number().int().min(-128).max(127).default(0),
});
export type DeviceStatusUplink = z.infer<typeof DeviceStatusUplink>;

// === EUI-64 → serial roster (cloud -> gateway) ===
//
// `tb/<gw>/devices/roster` (retained) + `tb/<gw>/devices/joined`. The
// gateway maps mesh peers to serials and short addresses with it.

export const DeviceRosterEntry = z.object({
  eui64Hex: Eui64Hex,
  serial: DeviceCode,
  // Missing = unknown variant.
  hwModel: KnownHwModelCode.optional(),
  // Short address the cloud allocated (0x0001..0xEFFF); missing = none yet.
  shortAddr: z.number().int().min(0x0001).max(0xefff).optional(),
});
export type DeviceRosterEntry = z.infer<typeof DeviceRosterEntry>;

export const DevicesRosterPayload = z.object({
  // DevicesRoster.tenant_id on the wire; carries the network id (one
  // network, no tenants).
  networkId: z.string().uuid(),
  // The complete set, so a freshly subscribed gateway rebuilds from one message.
  devices: z.array(DeviceRosterEntry),
  generatedAt: z.coerce.date(),
});
export type DevicesRosterPayload = z.infer<typeof DevicesRosterPayload>;

export const DeviceJoinedPayload = z.object({
  eui64Hex: Eui64Hex,
  serial: DeviceCode,
  joinedAt: z.coerce.date(),
});
export type DeviceJoinedPayload = z.infer<typeof DeviceJoinedPayload>;

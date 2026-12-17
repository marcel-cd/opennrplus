// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { KnownHwModelCode } from '../entities/hw-models.js';
import { DeviceCode, Eui64Hex, GatewayCode } from '../entities/ids.js';
import { JoinHow, JoinLogEvent } from '../entities/join-log.js';
import { AirtimeProfileReport } from '../entities/network-config.js';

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
  // Its radio's image version; absent until the host knows it. One the
  // shape does not take is left out, never the status with it.
  radioFirmware: FirmwareString.optional().catch(undefined),
  uptimeSec: z.number().int().nonnegative(),
  nodeCount: z.number().int().nonnegative(),
  meshDepth: z.number().int().min(0).max(16),
  region: z.string().optional(),
  // Compiled-in hardware-model code; 0 = unset.
  hwModel: z.number().int().min(0).max(255).default(0),
  // Joining at the gateway: seconds left, 0 closed, -1 until
  // closed; which window (Remote if the operator's is open).
  joiningLeftSec: z.number().int().min(-1).default(0),
  joiningHow: JoinHow.optional(),
  // Its airtime profiles: in the first status after connecting
  // and after the radio reported them; absent otherwise.
  airtime: z.array(AirtimeProfileReport).max(8).optional(),
});
export type GatewayStatusUplink = z.infer<typeof GatewayStatusUplink>;

// A Report of a device's diagnostics round, from a node
// (dev/<eui64>/status) or the gateway's radio or host (gw/diag).
export const DiagUplink = z.object({
  ts: z.coerce.date(),
  source: z.enum(['node', 'radio', 'host']),
  seq: z.number().int().nonnegative(),
  // A full round; else only what changed, the counters as their rise.
  full: z.boolean(),
  sections: z
    .array(
      z.object({ section: z.string().min(1).max(32), data: z.record(z.string(), z.unknown()) }),
    )
    .min(1)
    .max(16),
});
export type DiagUplink = z.infer<typeof DiagUplink>;

// Gateway-level lifecycle event on `tb/<gw>/gw/event`, routed into
// `gateway_audit`.
export const GatewayEventType = z.enum(['boot', 'ota_progress', 'error', 'update_file']);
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

// What a node is (OnrpNodeInfo): its hardware model, the
// running image's version as MCUboot has it, the source it was built from;
// once after each start and each join.
export const NodeInfoUplink = z.object({
  ts: z.coerce.date(),
  hwModel: z.number().int().min(0).max(255),
  firmware: FirmwareString,
  build: FirmwareString.optional(),
});
export type NodeInfoUplink = z.infer<typeof NodeInfoUplink>;

// A node's word on the software update (NodeUpdateReport): its
// state in the update process the gateway's CDD names.
// not_in: another model's file and no children to pass it on to.
export const NodeUpdateState = z.enum([
  'receiving',
  'waiting',
  'has_file',
  'installing',
  'failed',
  'not_in',
]);
export type NodeUpdateState = z.infer<typeof NodeUpdateState>;
export const NodeUpdateReason = z.enum([
  'no_key',
  'wrong_key',
  'bad_image',
  'no_room',
  'flash_error',
  'not_started',
]);
export type NodeUpdateReason = z.infer<typeof NodeUpdateReason>;
export const NodeUpdateUplink = z.object({
  ts: z.coerce.date(),
  processId: z.number().int().min(0).max(255),
  imageId: z.number().int().min(0).max(0xffff),
  state: NodeUpdateState,
  percent: z.number().int().min(0).max(100),
  // Its own file (product, hardware model, not the version it runs).
  forThisNode: z.boolean(),
  // The file's header is read: forThisNode says whose the file is. False
  // before it, and from a node whose firmware does not say it.
  headerRead: z.boolean(),
  reason: NodeUpdateReason.optional(),
});
export type NodeUpdateUplink = z.infer<typeof NodeUpdateUplink>;

// The gateway's join server on `tb/<gw>/gw/join`: a node in
// its registry, and one decision of its join log.
export const JoinNodeUplink = z.object({
  ts: z.coerce.date(),
  // record, need: the node's join record moved on; this gateway
  // serves the node without one and asks for it.
  change: z.enum(['admitted', 'rejoined', 'removed', 'sync', 'pending', 'keys', 'record', 'need']),
  eui64Hex: Eui64Hex,
  // P-256 x || y (K1); absent for a removal.
  publicKeyHex: z
    .string()
    .regex(/^[0-9a-f]{128}$/)
    .optional(),
  longRdId: z.number().int().min(0).max(0xefff),
  hwModel: z.number().int().min(0).max(255),
  how: JoinHow.optional(),
  // The newest Key Index of the MAC keys it holds (TS 103 636-4 6.4.3.1).
  keyIndex: z.number().int().min(0).max(3).default(0),
  // The gateway's record of the node's join, at most 128 octets:
  // kept and handed on, never read, shown or logged.
  joinRecordHex: z
    .string()
    .regex(/^([0-9a-f]{2}){1,128}$/)
    .optional(),
});
export type JoinNodeUplink = z.infer<typeof JoinNodeUplink>;

export const JoinLogUplink = z.object({
  ts: z.coerce.date(),
  seq: z.number().int().nonnegative(),
  // Unix seconds, or the gateway's uptime below 10^9 (no time yet).
  t: z.number().int().nonnegative(),
  event: JoinLogEvent,
  eui64Hex: Eui64Hex.optional(),
  detail: z.number().int(),
  reason: z.string().max(31).optional(),
  how: JoinHow.optional(),
});
export type JoinLogUplink = z.infer<typeof JoinLogUplink>;

// === The node registry to the gateways (cloud -> gateway) ===
//
// `tb/<gw>/devices/roster` (retained). The joined nodes: the gateway maps
// mesh peers to EUI-64s and Long RD IDs with them. The ones the cloud
// decided on (J2): Known and approved ones its join server
// admits when their key matches `keyFpHex`, blocked ones it refuses.

export const DeviceRosterState = z.enum(['joined', 'known', 'approved', 'blocked']);
export type DeviceRosterState = z.infer<typeof DeviceRosterState>;

export const DeviceRosterEntry = z.object({
  eui64Hex: Eui64Hex,
  // A node registered by the lab has one; one joined Local has none.
  serial: DeviceCode.optional(),
  // Missing = unknown variant.
  hwModel: KnownHwModelCode.optional(),
  // Long RD ID the cloud allocated (0x0001..0xEFFF); missing = none yet.
  longRdId: z.number().int().min(0x0001).max(0xefff).optional(),
  state: DeviceRosterState,
  // Known, approved: the first 16 octets of SHA-256(x || y), hex.
  keyFpHex: z
    .string()
    .regex(/^[0-9a-f]{32}$/)
    .optional(),
});
export type DeviceRosterEntry = z.infer<typeof DeviceRosterEntry>;

export const DevicesRosterPayload = z.object({
  // DevicesRoster.network_uuid: the cloud's UUID of the network.
  networkId: z.string().uuid(),
  // The complete set, so a freshly subscribed gateway rebuilds from one message.
  devices: z.array(DeviceRosterEntry),
  generatedAt: z.coerce.date(),
});
export type DevicesRosterPayload = z.infer<typeof DevicesRosterPayload>;

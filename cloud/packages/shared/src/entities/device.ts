// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { DeviceCode, DeviceId, Eui64Hex } from './ids.js';

// A node that joined, through a gateway's join server (doc/join/protocol.org).
// `code` is its serial, or its EUI-64 in hex when it has none; the status
// fields come from its status reports.
export const Device = z.object({
  id: DeviceId,
  code: z.union([DeviceCode, Eui64Hex]),
  name: z.string().max(120).nullable(),
  battery: z.number().int().min(0).max(100),
  signal: z.number().int().min(0).max(4),
  // The running image's version (its MCUboot header) and the source it was
  // built from (git describe), from its info; null: not
  // reported yet.
  firmware: z.string().nullable(),
  firmwareBuild: z.string().nullable(),
  // Hardware-variant code (hw-models.ts): from its info, before that the
  // node registry's (its Join Request).
  hwModel: z.number().int().min(0).max(255).nullable(),
  // Cloud-stamped ingress time (drives the online/offline UI).
  lastSeenAt: z.coerce.date().nullable(),
  // It said it restarts (an update taken into use): offline from
  // then until it is heard again (lastSeenAt later than this).
  offlineSince: z.coerce.date().nullable(),
  // The gateway its data comes through: the one its last report came by;
  // before its first report, the one that admitted it. Null: neither is
  // known (that gateway was removed).
  servedByGatewayId: z.string().uuid().nullable(),
  // Its last message's way to the gateway, as the gateway told it: the
  // hops (1: straight to the gateway) and how long it took, ms. Null: the
  // gateway did not say.
  lastHopCount: z.number().int().nonnegative().nullable(),
  lastDelayMs: z.number().int().nonnegative().nullable(),
  // Node-reported wall-clock from the frame's `ts`, for clock-skew checks.
  reportedAt: z.coerce.date().nullable(),
  // Adaptive TX power from the last status report; NULL = no report yet.
  txPowerToParentDbm: z.number().int().nullable(),
  parentPathLossDb: z.number().int().nonnegative().nullable(),
  ackBroadcastTxPowerDbm: z.number().int().nullable(),
  // The newest Key Index of the network's MAC keys it holds;
  // null: not reported yet.
  keyIndex: z.number().int().min(0).max(3).nullable(),
  createdAt: z.coerce.date(),
  updatedAt: z.coerce.date(),
});
export type Device = z.infer<typeof Device>;

export const UpdateDeviceInput = z.object({
  name: z.string().max(120).nullable().optional(),
});
export type UpdateDeviceInput = z.infer<typeof UpdateDeviceInput>;

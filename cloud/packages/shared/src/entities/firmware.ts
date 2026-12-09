// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

// Node update files the operator uploaded (plan 7.1d, doc/node/update.org):
// TS 103 874-4's OTA file and what it says in clear. Hashes in hex.
export const FirmwareImage = z.object({
  id: z.string().uuid(),
  hwModel: z.number().int().min(0).max(255),
  version: z.string(),
  // The file's length; the MCUboot image's unpacked.
  size: z.number().int().positive(),
  imageLength: z.number().int().positive(),
  imageHash: z.string(),
  // OTA Software Image ID (CRC-16) and the product's UUID.
  imageId: z.number().int().min(0).max(0xffff),
  vendor: z.string(),
  note: z.string().nullable(),
  uploadedAt: z.coerce.date(),
});
export type FirmwareImage = z.infer<typeof FirmwareImage>;

/** The largest update file the cloud takes (the standard's store is at least 1 MB). */
export const FIRMWARE_IMAGE_MAX = 1024 * 1024;

// The node update in the network (plan 7.1c, doc/node/update.org): two
// steps. First every node gets the file (the routers pass it on); only when
// they all have it are they told to install it — a router that installed
// early would cut its children off.
export const UpdateStep = z.enum(['none', 'bringing', 'installing', 'stopped']);
export type UpdateStep = z.infer<typeof UpdateStep>;

// A node in the update: what it runs and its last word on the update.
export const UpdateNode = z.object({
  deviceId: z.string().uuid(),
  name: z.string(),
  hwModel: z.number().int().nullable(),
  firmware: z.string().nullable(),
  // null: it said nothing in this update yet.
  state: z.enum(['receiving', 'waiting', 'has_file', 'installing', 'failed', 'not_in']).nullable(),
  percent: z.number().int().min(0).max(100),
  // A node of another model that keeps the file only to pass it on.
  passesOn: z.boolean(),
  reason: z.string().nullable(),
  at: z.coerce.date().nullable(),
  // When the cloud last heard from the node at all (any uplink).
  seenAt: z.coerce.date().nullable(),
});
export type UpdateNode = z.infer<typeof UpdateNode>;

// What a gateway said last about an update file it was sent (its event).
export const GatewayUpdateFile = z.object({
  gatewayId: z.string().uuid(),
  code: z.string(),
  name: z.string().nullable(),
  imageId: z.number().int().nullable(),
  stored: z.boolean().nullable(),
  reason: z.string().nullable(),
  at: z.coerce.date().nullable(),
});
export type GatewayUpdateFile = z.infer<typeof GatewayUpdateFile>;

export const UpdateStatus = z.object({
  step: UpdateStep,
  firmwareId: z.string().uuid().nullable(),
  processId: z.number().int().min(0).max(255),
  since: z.coerce.date().nullable(),
  // The nodes of the file's model, then the others that pass it on.
  nodes: z.array(UpdateNode),
  gateways: z.array(GatewayUpdateFile),
});
export type UpdateStatus = z.infer<typeof UpdateStatus>;

export const StartUpdateInput = z.object({ firmwareId: z.string().uuid() });
export type StartUpdateInput = z.infer<typeof StartUpdateInput>;
// Install although some nodes have no file yet (they are left out).
export const InstallUpdateInput = z.object({ evenIfMissing: z.boolean().default(false) });
export type InstallUpdateInput = z.infer<typeof InstallUpdateInput>;

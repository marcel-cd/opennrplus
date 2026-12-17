// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

// Node update files the operator uploaded (doc/node/update.org):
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

// The node update in the network (doc/node/update.org): two
// steps. First every node gets the file (the routers pass it on); only when
// they all have it are they told to install it — a router that installed
// early would cut its children off. An update for several hardware models
// runs the two steps once for each model's file, one file after the other.
// 'done': the last file is installed on every node of its model and stays
// in effect — a node of that model that joins later, or comes back, gets
// it from its parent and installs it, also while the cloud is not there.
export const UpdateStep = z.enum(['none', 'bringing', 'installing', 'done', 'stopped']);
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
  // A node of the file's model whose report says the file is not its own
  // (another product's): it passes it on, or is not in it. The update does
  // not wait for it.
  notItsFile: z.boolean(),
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

// A file that waits for its turn in the update: the network carries one
// file at a time, so the hardware models are updated one after the other.
export const QueuedUpdate = z.object({
  firmwareId: z.string().uuid(),
  version: z.string(),
  hwModel: z.number().int().min(0).max(255),
});
export type QueuedUpdate = z.infer<typeof QueuedUpdate>;

export const UpdateStatus = z.object({
  step: UpdateStep,
  firmwareId: z.string().uuid().nullable(),
  processId: z.number().int().min(0).max(255),
  since: z.coerce.date().nullable(),
  // The nodes of the file's model, then the others that pass it on.
  nodes: z.array(UpdateNode),
  gateways: z.array(GatewayUpdateFile),
  // The files that follow the current one, in their order.
  next: z.array(QueuedUpdate),
  // The operator installed once: the files that follow are installed
  // without asking, as soon as their nodes have them.
  autoInstall: z.boolean(),
});
export type UpdateStatus = z.infer<typeof UpdateStatus>;

/** The most files one update takes: one per hardware model. */
export const UPDATE_FILES_MAX = 16;

// One file per hardware model, in the order they are brought. A body with
// a single `firmwareId` is the same as a list of one.
export const StartUpdateInput = z
  .union([
    z.object({ firmwareIds: z.array(z.string().uuid()).min(1).max(UPDATE_FILES_MAX) }),
    z.object({ firmwareId: z.string().uuid() }),
  ])
  .transform((v) => ({ firmwareIds: 'firmwareIds' in v ? v.firmwareIds : [v.firmwareId] }));
export type StartUpdateInput = z.infer<typeof StartUpdateInput>;
// Install although some nodes have no file yet (they are left out).
export const InstallUpdateInput = z.object({ evenIfMissing: z.boolean().default(false) });
export type InstallUpdateInput = z.infer<typeof InstallUpdateInput>;

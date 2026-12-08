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

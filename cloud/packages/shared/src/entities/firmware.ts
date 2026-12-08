// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

// Node firmware the operator uploaded (plan 7.1d, doc/node/update.org): a
// signed MCUboot image and what it says of itself. Hashes in hex.
export const FirmwareImage = z.object({
  id: z.string().uuid(),
  hwModel: z.number().int().min(0).max(255),
  version: z.string(),
  size: z.number().int().positive(),
  imageHash: z.string(),
  keyHash: z.string().nullable(),
  note: z.string().nullable(),
  uploadedAt: z.coerce.date(),
});
export type FirmwareImage = z.infer<typeof FirmwareImage>;

/** The largest image the cloud takes: a node's second slot is 832 KB at most. */
export const FIRMWARE_IMAGE_MAX = 1024 * 1024;

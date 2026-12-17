// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

// The gateway's own update (rule U1, doc/gateway/update.org): one file, the
// host's ESP-IDF application image with the radio's MCUboot image inside.

/** The project name in a gateway image's application description. */
export const GATEWAY_IMAGE_PROJECT = 'onrp_gateway_host';

/** The largest gateway image: the host's OTA slot, 1 536 KiB. */
export const GATEWAY_IMAGE_MAX = 1_572_864;

// An image the operator uploaded: its version and project from its
// application description, its length, the file's SHA-256 in hex.
export const GatewayImage = z.object({
  id: z.string().uuid(),
  version: z.string(),
  project: z.string(),
  size: z.number().int().positive(),
  sha256: z.string(),
  uploadedAt: z.coerce.date(),
});
export type GatewayImage = z.infer<typeof GatewayImage>;

// Where a gateway's update stands, by the last word on it: the cloud's
// (sent, not_sent: the broker did not take it) or the gateway's
// (TYPE_OTA_PROGRESS on tb/<gw>/gw/event).
export const GatewayUpdateState = z.enum([
  'sent',
  'not_sent',
  'receiving',
  'stored',
  'refused',
  'trial',
  'good',
  'rolled_back',
]);
export type GatewayUpdateState = z.infer<typeof GatewayUpdateState>;

// A gateway's last update: the image's version; `from` the one it ran
// before (trial); `running` the one it went back to (rolled_back); the
// reason of a refusal or a rollback; `at` when the cloud heard it.
export const GatewayUpdate = z.object({
  state: GatewayUpdateState,
  version: z.string().nullable(),
  from: z.string().nullable(),
  running: z.string().nullable(),
  reason: z.string().nullable(),
  // What the new image's check of its radio found (its trial event), kept
  // when that image went back: why a radio did not take its image.
  radio: z.string().nullable().optional(),
  at: z.coerce.date(),
});
export type GatewayUpdate = z.infer<typeof GatewayUpdate>;

/** POST /api/gateways/:id/update: the image to send. */
export const StartGatewayUpdateInput = z.object({ imageId: z.string().uuid() });
export type StartGatewayUpdateInput = z.infer<typeof StartGatewayUpdateInput>;

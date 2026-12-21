// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { HW_MODELS_BY_CODE, HW_MODELS_BY_KIND } from './hw-models.js';

// The gateway's own update (rule U1, doc/gateway/update.org): one file, the
// host's ESP-IDF application image with the radio's MCUboot image inside.

/** The project name in a gateway image's application description. */
export const GATEWAY_IMAGE_PROJECT = 'onrp_gateway_host';

/** The largest gateway image: the host's OTA slot, 1 536 KiB. */
export const GATEWAY_IMAGE_MAX = 1_572_864;

/**
 * The chip an ESP-IDF image is for: its header's chip ID (esp_image_header_t,
 * offset 12, ESP-IDF's esp_chip_id_t) by name. A host refuses an image of
 * another chip only at the end of its download: the cloud sends a gateway
 * only one for its own (gatewayImageMismatch()).
 */
export const ESP_CHIPS: Readonly<Record<number, string>> = Object.freeze({
  0: 'ESP32',
  2: 'ESP32-S2',
  5: 'ESP32-C3',
  9: 'ESP32-S3',
  12: 'ESP32-C2',
  13: 'ESP32-C6',
  16: 'ESP32-H2',
  18: 'ESP32-P4',
});

/** The chip's name; `chip <id>` for one not in ESP_CHIPS. */
export function espChipName(id: number): string {
  return ESP_CHIPS[id] ?? `chip ${id}`;
}

/** The gateway models' chips, with the models: "ESP32 (Gateway-DK-PoE)". */
export function gatewayChips(): string {
  return HW_MODELS_BY_KIND.gateway.map((m) => `${m.chip} (${m.slug})`).join(', ');
}

/**
 * Why an image for `chip` does not fit a gateway of `hwModel` (the one it
 * reports, else the one of its hello), null when it fits. A gateway whose
 * model the cloud does not know gets none: it cannot tell what it runs on.
 */
export function gatewayImageMismatch(
  chip: string,
  hwModel: number | null | undefined,
): string | null {
  const m = hwModel ? HW_MODELS_BY_CODE[hwModel] : undefined;
  if (!m?.chip) {
    return `its hardware model (${hwModel || 'none'}) is no gateway model known here: the cloud cannot tell whether an image for ${chip} fits`;
  }
  return m.chip === chip
    ? null
    : `the image is for ${chip}, the gateway (${m.slug}) runs on ${m.chip}`;
}

// An image the operator uploaded: its version and project from its
// application description, the chip from its header, its length, the
// file's SHA-256 in hex.
export const GatewayImage = z.object({
  id: z.string().uuid(),
  version: z.string(),
  project: z.string(),
  chip: z.string(),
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

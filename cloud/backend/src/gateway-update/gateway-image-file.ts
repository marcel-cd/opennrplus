// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createHash } from 'node:crypto';
import {
  espChipName,
  GATEWAY_IMAGE_MAX,
  GATEWAY_IMAGE_PROJECT,
  gatewayChips,
  HW_MODELS_BY_KIND,
} from '@opennrplus/shared';

/**
 * A gateway image (doc/gateway/update.org, "The image"): the host's ESP-IDF
 * application image as esptool makes it. Its image header starts with
 * 0xE9 and names the chip at offset 12 (chip_id, 16 bits); the first
 * segment's data, at offset 32, starts with the
 * application description (esp_app_desc_t): magic 0xABCD5432 (little
 * endian), secure_version (4), reserved (8), version (32), project_name
 * (32), time, date, idf_ver, app_elf_sha256 — 256 octets in all. The
 * cloud reads what it shows; the gateway checks the image itself.
 */
export interface GatewayImageFile {
  version: string;
  project: string;
  /** esp_image_header_t.chip_id: the host chip it is for. */
  chipId: number;
  size: number;
  /** SHA-256 of the whole file. */
  sha256: Buffer;
}

const IMAGE_MAGIC = 0xe9;
const CHIP_AT = 12;
const DESC_AT = 32;
const DESC_MAGIC = 0xabcd5432;
const DESC_LEN = 256;
const VERSION_AT = DESC_AT + 16;
const PROJECT_AT = DESC_AT + 48;
const NAME_LEN = 32;

export class GatewayImageError extends Error {}

/** A NUL-terminated text field; only printable ASCII is taken. */
function cText(buf: Buffer, at: number, len: number): string | null {
  const field = buf.subarray(at, at + len);
  const end = field.indexOf(0);
  const text = field.subarray(0, end === -1 ? len : end).toString('latin1');
  return /^[\x20-\x7e]*$/.test(text) ? text.trim() : null;
}

/** Reads and checks a gateway image; throws GatewayImageError with the reason. */
export function readGatewayImage(buf: Buffer): GatewayImageFile {
  if (buf.length > GATEWAY_IMAGE_MAX) {
    throw new GatewayImageError(
      `too big: ${buf.length} octets, the gateway's slot holds at most ${GATEWAY_IMAGE_MAX}`,
    );
  }
  if (buf.length < DESC_AT + DESC_LEN) {
    throw new GatewayImageError('too short for a gateway image: upload gateway-<version>.bin');
  }
  if (buf.readUInt8(0) !== IMAGE_MAGIC) {
    throw new GatewayImageError(
      'not an ESP-IDF application image (no 0xE9 at its start): upload gateway-<version>.bin',
    );
  }
  if (buf.readUInt32LE(DESC_AT) !== DESC_MAGIC) {
    throw new GatewayImageError('no application description in it (magic 0xABCD5432 missing)');
  }
  const project = cText(buf, PROJECT_AT, NAME_LEN);
  if (project !== GATEWAY_IMAGE_PROJECT) {
    throw new GatewayImageError(
      `an image of ${project ? `"${project}"` : 'an unknown project'}, not of the gateway host (${GATEWAY_IMAGE_PROJECT})`,
    );
  }
  const version = cText(buf, VERSION_AT, NAME_LEN);
  if (!version) throw new GatewayImageError('its version is empty or not readable');
  const chipId = buf.readUInt16LE(CHIP_AT);
  const chip = espChipName(chipId);
  if (!HW_MODELS_BY_KIND.gateway.some((m) => m.chip === chip)) {
    throw new GatewayImageError(
      `an image for ${chip}: no gateway runs on it (the gateways: ${gatewayChips()})`,
    );
  }
  return {
    version,
    project,
    chipId,
    size: buf.length,
    sha256: createHash('sha256').update(buf).digest(),
  };
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createHash } from 'node:crypto';
import { describe, expect, it } from 'vitest';
import { GatewayImageError, readGatewayImage } from './gateway-image-file.js';

/** An image as esptool lays it out: header, segment header, esp_app_desc_t, filler. */
function image(
  o: {
    magic?: number;
    chip?: number;
    descMagic?: number;
    project?: string;
    version?: string;
    size?: number;
  } = {},
): Buffer {
  const buf = Buffer.alloc(o.size ?? 4096, 0x5a);
  buf.fill(0, 0, 32 + 256);
  buf.writeUInt8(o.magic ?? 0xe9, 0);
  buf.writeUInt8(4, 1); // segment count
  buf.writeUInt16LE(o.chip ?? 0, 12); // chip_id: ESP32
  buf.writeUInt32LE(o.descMagic ?? 0xabcd5432, 32);
  buf.write(o.version ?? 'v0.3.0-12-g1a2b3c4', 32 + 16, 32, 'latin1');
  buf.write(o.project ?? 'onrp_gateway_host', 32 + 48, 32, 'latin1');
  buf.write('12:00:00', 32 + 80, 16, 'latin1');
  return buf;
}

describe('readGatewayImage (esp_app_desc_t at offset 32)', () => {
  it('reads version, project, size and the file hash', () => {
    const buf = image();
    const f = readGatewayImage(buf);
    expect(f.version).toBe('v0.3.0-12-g1a2b3c4');
    expect(f.project).toBe('onrp_gateway_host');
    expect(f.size).toBe(4096);
    expect(f.sha256.equals(createHash('sha256').update(buf).digest())).toBe(true);
  });

  it('reads the chip it is for from the header', () => {
    expect(readGatewayImage(image()).chipId).toBe(0);
    expect(readGatewayImage(image({ chip: 9 })).chipId).toBe(9);
  });

  it('refuses an image for a chip no gateway runs on', () => {
    expect(() => readGatewayImage(image({ chip: 5 }))).toThrow(/ESP32-C3: no gateway runs on it/);
    expect(() => readGatewayImage(image({ chip: 99 }))).toThrow(/chip 99/);
  });

  it('takes a version that fills its 32 octets', () => {
    const v = 'x'.repeat(32);
    expect(readGatewayImage(image({ version: v })).version).toBe(v);
  });

  it('takes the largest image the slot holds', () => {
    expect(readGatewayImage(image({ size: 1_572_864 })).size).toBe(1_572_864);
  });

  it('refuses what is not a gateway image', () => {
    expect(() => readGatewayImage(Buffer.from('hello'))).toThrow(GatewayImageError);
    expect(() => readGatewayImage(image({ magic: 0x00 }))).toThrow(/0xE9/);
    expect(() => readGatewayImage(image({ descMagic: 0x12345678 }))).toThrow(/description/);
    expect(() => readGatewayImage(image({ project: 'other_app' }))).toThrow(/"other_app"/);
    expect(() => readGatewayImage(image({ version: '' }))).toThrow(/version/);
    expect(() => readGatewayImage(image({ version: 'v1\x01' }))).toThrow(/version/);
  });

  it('refuses one bigger than the slot', () => {
    expect(() => readGatewayImage(image({ size: 1_572_865 }))).toThrow(/too big/);
  });
});

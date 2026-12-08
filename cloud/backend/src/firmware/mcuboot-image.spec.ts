// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createHash } from 'node:crypto';
import { describe, expect, it } from 'vitest';
import { ImageError, readMcubootImage, TLV_HW_MODEL } from './mcuboot-image.js';

function tlvArea(magic: number, items: [number, Buffer][]): Buffer {
  const body = Buffer.concat(
    items.map(([t, v]) => {
      const h = Buffer.alloc(4);
      h.writeUInt16LE(t, 0);
      h.writeUInt16LE(v.length, 2);
      return Buffer.concat([h, v]);
    }),
  );
  const info = Buffer.alloc(4);
  info.writeUInt16LE(magic, 0);
  info.writeUInt16LE(body.length + 4, 2);
  return Buffer.concat([info, body]);
}

/** An image as imgtool lays it out: header, body, protected TLVs, hash, key hash, signature. */
function image(o: { model?: number; flags?: number; sig?: boolean; spoil?: boolean } = {}): Buffer {
  const hdr = Buffer.alloc(0x200);
  const body = Buffer.alloc(1000, 0x5a);
  const prot =
    o.model == null ? Buffer.alloc(0) : tlvArea(0x6908, [[TLV_HW_MODEL, Buffer.from([o.model])]]);
  hdr.writeUInt32LE(0x96f3b83d, 0);
  hdr.writeUInt16LE(0x200, 8);
  hdr.writeUInt16LE(prot.length, 10);
  hdr.writeUInt32LE(body.length, 12);
  hdr.writeUInt32LE(o.flags ?? 0, 16);
  hdr.writeUInt8(1, 20);
  hdr.writeUInt8(2, 21);
  hdr.writeUInt16LE(3, 22);
  hdr.writeUInt32LE(4, 24);
  const signed = Buffer.concat([hdr, body, prot]);
  const hash = createHash('sha256').update(signed).digest();
  if (o.spoil) body.writeUInt8(body.readUInt8(10) ^ 1, 10);
  const un: [number, Buffer][] = [
    [0x10, hash],
    [0x01, Buffer.alloc(32, 0x11)],
  ];
  if (o.sig !== false) un.push([0x22, Buffer.alloc(71, 0x22)]);
  return Buffer.concat([hdr, body, prot, tlvArea(0x6907, un)]);
}

describe('readMcubootImage (plan 7.1d)', () => {
  it('reads version, model, hashes and size', () => {
    const buf = image({ model: 65 });
    const i = readMcubootImage(buf);
    expect(i.version).toBe('1.2.3+4');
    expect(i.hwModel).toBe(65);
    expect(i.keyHash?.toString('hex')).toBe('11'.repeat(32));
    expect(i.size).toBe(buf.length);
  });

  it('an image without the model TLV names none', () => {
    expect(readMcubootImage(image()).hwModel).toBeNull();
  });

  it('refuses what is not a signed, whole MCUboot image', () => {
    expect(() => readMcubootImage(Buffer.from('hello'))).toThrow(ImageError);
    expect(() => readMcubootImage(image({ model: 64, spoil: true }))).toThrow(/hash/);
    expect(() => readMcubootImage(image({ model: 64, sig: false }))).toThrow(/not signed/);
    expect(() => readMcubootImage(image({ model: 64, flags: 0x04 }))).toThrow(/encrypted/);
    expect(() => readMcubootImage(image({ model: 64 }).subarray(0, 900))).toThrow(ImageError);
  });
});

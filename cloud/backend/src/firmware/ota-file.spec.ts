// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { crc16, OtaFileError, readOtaFile } from './ota-file.js';

/** An update file as onrp_ota.py packs it, the encrypted part as filler. */
function file(o: { model?: number; spoil?: boolean; vendorType?: number } = {}): Buffer {
  const clear = Buffer.alloc(58);
  clear.writeUInt8(1, 0);
  clear.writeUInt8(o.model ?? 65, 1);
  clear.writeUInt8(1, 2);
  clear.writeUInt8(2, 3);
  clear.writeUInt16BE(3, 4);
  clear.writeUInt32BE(4, 6);
  clear.writeUInt32BE(363341, 10);
  clear.fill(0xab, 14, 46);
  const body = Buffer.concat([clear, Buffer.alloc(500, 0x5a)]);
  const head = Buffer.alloc(24);
  head.writeUInt32BE(body.length, 1);
  head.writeUInt16BE(crc16(body), 5);
  head.writeUInt8(o.vendorType ?? 2, 7);
  Buffer.from('6f6e727000004000800000000000000a', 'hex').copy(head, 8);
  if (o.spoil) body.writeUInt8(body.readUInt8(100) ^ 1, 100);
  return Buffer.concat([head, body]);
}

describe('readOtaFile (TS 103 874-4 4.2, plan 7.1d)', () => {
  it('CRC-16 of TS 103 636-3 6.1.2: XMODEM, check value 0x31c3', () => {
    expect(crc16(Buffer.from('123456789'))).toBe(0x31c3);
  });

  it('reads vendor, image ID, model, version, lengths and hash', () => {
    const buf = file();
    const f = readOtaFile(buf);
    expect(f.vendor).toBe('6f6e7270-0000-4000-8000-00000000000a');
    expect(f.hwModel).toBe(65);
    expect(f.version).toBe('1.2.3+4');
    expect(f.imageLength).toBe(363341);
    expect(f.imageHash.toString('hex')).toBe('ab'.repeat(32));
    expect(f.size).toBe(buf.length);
  });

  it('refuses what is not a whole update file', () => {
    expect(() => readOtaFile(Buffer.from('hello'))).toThrow(OtaFileError);
    expect(() => readOtaFile(file({ spoil: true }))).toThrow(/image ID/);
    expect(() => readOtaFile(file({ vendorType: 3 }))).toThrow(/UUID/);
    expect(() => readOtaFile(file().subarray(0, 300))).toThrow(/length/);
  });
});

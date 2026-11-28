// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { generateKeyPairSync } from 'node:crypto';
import { describe, expect, it } from 'vitest';
import { parsePemPublicKeyToRawXY } from './pem.js';

describe('parsePemPublicKeyToRawXY', () => {
  // Golden vector generated from openssl:
  //   openssl ecparam -genkey -name prime256v1 -noout -out /tmp/k.pem
  //   openssl ec -in /tmp/k.pem -pubout -outform PEM   # → the PEM below
  //   openssl ec -in /tmp/k.pem -pubout -outform DER \
  //     | tail -c 64 | xxd -p -c 64                    # → the XY below
  // Pinning this vector ensures our PEM-to-X||Y conversion matches
  // what `openssl ec -pubout` itself produces — the reference path
  // the node-side toolchain uses to burn the same bytes into NVS.
  const KAT_PEM = [
    '-----BEGIN PUBLIC KEY-----',
    'MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE5KSrYhps7w/CpzOFrB4i/a4K6X6M',
    '6FF/MzqFHFo5SCs5H6JsOjyPOsOIpLk7mqUmEbek+8bQig4/I0Wsm+foxg==',
    '-----END PUBLIC KEY-----',
    '',
  ].join('\n');
  const KAT_XY_HEX =
    'e4a4ab621a6cef0fc2a73385ac1e22fdae0ae97e8ce8517f333a851c5a39482b' +
    '391fa26c3a3c8f3ac388a4b93b9aa52611b7a4fbc6d08a0e3f2345ac9be7e8c6';

  it('decodes a P-256 SPKI PEM to 64 raw bytes X||Y (golden vector)', () => {
    const out = parsePemPublicKeyToRawXY(KAT_PEM);
    expect(out.length).toBe(64);
    expect(Buffer.from(out).toString('hex')).toBe(KAT_XY_HEX);
  });

  it('round-trips a freshly-generated P-256 key', () => {
    // Sanity: any P-256 key we generate locally must round-trip.
    const { publicKey } = generateKeyPairSync('ec', { namedCurve: 'P-256' });
    const pem = publicKey.export({ format: 'pem', type: 'spki' }).toString();
    const out = parsePemPublicKeyToRawXY(pem);
    expect(out.length).toBe(64);
  });

  it('rejects garbage PEM', () => {
    expect(() => parsePemPublicKeyToRawXY('not a pem')).toThrow(/parse failed/);
  });

  it('rejects a non-EC key (RSA)', () => {
    const { publicKey } = generateKeyPairSync('rsa', { modulusLength: 2048 });
    const pem = publicKey.export({ format: 'pem', type: 'spki' }).toString();
    expect(() => parsePemPublicKeyToRawXY(pem)).toThrow(/expected EC key/);
  });

  it('rejects the wrong curve (P-384)', () => {
    const { publicKey } = generateKeyPairSync('ec', { namedCurve: 'P-384' });
    const pem = publicKey.export({ format: 'pem', type: 'spki' }).toString();
    expect(() => parsePemPublicKeyToRawXY(pem)).toThrow(/expected P-256/);
  });
});

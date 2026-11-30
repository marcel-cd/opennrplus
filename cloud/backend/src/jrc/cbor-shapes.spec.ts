// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { encode as cborEncode } from 'cbor2';
import { describe, expect, it } from 'vitest';
import {
  decodeJoinRequest,
  decodeJoinResponse,
  encodeJoinResponse,
  type JoinResponseOk,
} from './cbor-shapes.js';

describe('JoinRequest decode', () => {
  it('decodes the minimal (empty) shape', () => {
    const bytes = cborEncode({});
    expect(decodeJoinRequest(bytes)).toEqual({});
  });

  it('decodes the full optional-field shape', () => {
    const bytes = cborEncode({ firmwareVersion: '0.1.0-dev', retryCount: 2 });
    expect(decodeJoinRequest(bytes)).toEqual({
      firmwareVersion: '0.1.0-dev',
      retryCount: 2,
    });
  });

  it('rejects non-map roots', () => {
    expect(() => decodeJoinRequest(cborEncode([1, 2, 3]))).toThrow(/CBOR map/);
    expect(() => decodeJoinRequest(cborEncode(42))).toThrow(/CBOR map/);
  });
});

describe('JoinResponse round-trip (integer-keyed CBOR)', () => {
  const fixtureOk: JoinResponseOk = {
    status: 'ok',
    macIntegrityKey: new Uint8Array(16).fill(0x11),
    macCipherKey: new Uint8Array(16).fill(0x22),
    networkId: 0xb65f445c,
    longRdId: 0x0002,
    issuedAt: 1715692800,
    cfg: { reportIntervalS: 300 },
  };

  it('round-trips an `ok` response', () => {
    const bytes = encodeJoinResponse(fixtureOk);
    const decoded = decodeJoinResponse(bytes);
    expect(decoded).toEqual(fixtureOk);
  });

  it('keeps the `ok` response small: it rides to the pledge in DECT NR+ segments', () => {
    // {1:"ok", 2:h(16), 3:h(16), 4:u32, 8:u32, 11:uint, 14:{1:uint}}
    expect(encodeJoinResponse(fixtureOk).length).toBe(61);
  });

  it('encodes with integer keys (wire contract)', () => {
    const bytes = encodeJoinResponse({
      status: 'pending',
      retryAfterS: 30,
    });
    // CBOR for `{1: "pending", 10: 30}` is:
    //   0xa2          map of 2 pairs
    //   0x01          uint 1 (key)
    //   0x67 70 65 6e 64 69 6e 67   tstr len 7 "pending"
    //   0x0a          uint 10 (key)
    //   0x18 0x1e     uint 30
    expect(Buffer.from(bytes).toString('hex')).toBe('a2016770656e64696e670a181e');
  });

  it('round-trips a `pending` response', () => {
    const bytes = encodeJoinResponse({ status: 'pending', retryAfterS: 30 });
    expect(decodeJoinResponse(bytes)).toEqual({ status: 'pending', retryAfterS: 30 });
  });

  it('round-trips a `blocked` response with reason', () => {
    const bytes = encodeJoinResponse({ status: 'blocked', reason: 'operator rejected' });
    expect(decodeJoinResponse(bytes)).toEqual({ status: 'blocked', reason: 'operator rejected' });
  });

  it('round-trips a `blocked` response without a reason', () => {
    const bytes = encodeJoinResponse({ status: 'blocked' });
    expect(decodeJoinResponse(bytes)).toEqual({ status: 'blocked' });
  });

  it('rejects an unknown status discriminator', () => {
    // Build a malformed CBOR map { 1: "garbage" } directly.
    const bytes = cborEncode(new Map<number, unknown>([[1, 'garbage']]));
    expect(() => decodeJoinResponse(bytes)).toThrow(/unknown JoinResponse status/);
  });

  it('rejects a malformed `ok` response (missing required field)', () => {
    // Drop the integrity key (key 2) — decoder must complain.
    const m = new Map<number, unknown>([
      [1, 'ok'],
      [3, new Uint8Array(16)],
      [4, 0xb65f445c],
      [8, 0],
      [11, 2],
      [14, new Map<number, unknown>([[1, 300]])],
    ]);
    const bytes = cborEncode(m);
    expect(() => decodeJoinResponse(bytes)).toThrow(/macIntegrityKey/);
  });
});

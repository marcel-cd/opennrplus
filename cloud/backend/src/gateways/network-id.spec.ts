// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { randomNetworkId } from './network-id.js';

// TS 103 636-4 4.2.3.1: neither the 24 MSB nor the 8 LSB of a Network ID are zero.
describe('randomNetworkId', () => {
  const from =
    (...draws: number[][]) =>
    () =>
      new Uint8Array(draws.shift() ?? [0xb6, 0x5f, 0x44, 0x5c]);

  it('takes a valid draw as it is', () => {
    expect(randomNetworkId(from([0xb6, 0x5f, 0x44, 0x5c]))).toBe(0xb65f445c);
  });

  it('draws again while the 8 LSB or the 24 MSB are zero', () => {
    expect(
      randomNetworkId(from([0x12, 0x34, 0x56, 0x00], [0x00, 0x00, 0x00, 0x7f], [1, 2, 3, 4])),
    ).toBe(0x01020304);
  });

  it('gives an unsigned 32-bit value', () => {
    expect(randomNetworkId(from([0xff, 0xff, 0xff, 0xff]))).toBe(0xffffffff);
  });
});

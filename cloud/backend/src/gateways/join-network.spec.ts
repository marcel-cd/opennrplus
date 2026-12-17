// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createECDH, createHash } from 'node:crypto';
import { describe, expect, it } from 'vitest';
import {
  blockRange,
  joinKeyFingerprint,
  joinKeyPublic,
  LAST_SINK_LONG_RD_ID,
  LONG_RD_BLOCK_MAX,
} from './join-network.js';

/** A P-256 private key as a gateway makes its join key (the cloud makes none). */
function newJoinKey(): Buffer {
  const ecdh = createECDH('prime256v1');
  ecdh.generateKeys();
  const sk = ecdh.getPrivateKey();
  return sk.length >= 32 ? sk : Buffer.concat([Buffer.alloc(32 - sk.length), sk]);
}

describe('Long RD ID blocks', () => {
  it('block 1 is 0x0100..0x01ff, the last ends at 0xefff, above every sink', () => {
    expect(blockRange(1)).toEqual({ first: 0x0100, last: 0x01ff });
    expect(blockRange(LONG_RD_BLOCK_MAX)).toEqual({ first: 0xef00, last: 0xefff });
    expect(blockRange(1).first).toBeGreaterThan(LAST_SINK_LONG_RD_ID);
  });
});

describe("the network's join key", () => {
  it('has a 64-octet public key from its 32-octet private key', () => {
    const sk = newJoinKey();
    expect(sk.length).toBe(32);
    const xy = joinKeyPublic(sk);
    expect(xy.length).toBe(64);
    // The same point another implementation derives from it.
    const ecdh = createECDH('prime256v1');
    ecdh.setPrivateKey(sk);
    expect(ecdh.getPublicKey().subarray(1).equals(xy)).toBe(true);
    expect(newJoinKey().equals(sk)).toBe(false);
  });

  it('has the fingerprint the nodes show: SHA-256(x || y), 16 octets', () => {
    const sk = newJoinKey();
    const fp = createHash('sha256').update(joinKeyPublic(sk)).digest('hex').slice(0, 32);
    expect(joinKeyFingerprint(sk)).toBe(fp);
    expect(fp).toMatch(/^[0-9a-f]{32}$/);
  });
});

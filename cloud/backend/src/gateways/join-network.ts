// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createECDH, createHash } from 'node:crypto';

/*
 * What every gateway of the network gets for its join server (plan 3.4c,
 * doc/architecture.org J3): the network's join key, the same at all of them
 * so the key a node pinned (K1) holds at every gateway, and a block of
 * Long RD IDs of its own for the nodes it admits (TS 103 636-4 4.2.3.2),
 * so two gateways never hand out the same one.
 *
 * Long RD IDs: the gateways' (sinks') own from the network counter,
 * 0x0001..0x00FF; block b (1..0xEF) is b × 0x100 .. b × 0x100 + 0xFF for
 * the nodes, up to 0xEFFF (the join servers' range, doc/node/identity.org).
 */

export const LONG_RD_BLOCK_SIZE = 0x100;
export const LONG_RD_BLOCK_MAX = 0xef;
export const LAST_SINK_LONG_RD_ID = 0x00ff;

export function blockRange(block: number): { first: number; last: number } {
  const first = block * LONG_RD_BLOCK_SIZE;
  return { first, last: first + LONG_RD_BLOCK_SIZE - 1 };
}

/** A new join key: a P-256 private key, 32 octets. */
export function newJoinKey(): Buffer {
  const ecdh = createECDH('prime256v1');
  ecdh.generateKeys();
  return pad32(ecdh.getPrivateKey());
}

/** Its public key x || y, 64 octets. */
export function joinKeyPublic(sk: Uint8Array): Buffer {
  const ecdh = createECDH('prime256v1');
  ecdh.setPrivateKey(Buffer.from(sk));
  return ecdh.getPublicKey().subarray(1); // drop the 0x04 of the uncompressed point
}

/** What a node shows for the key it pinned (`join`): SHA-256(x || y), 16 octets. */
export function joinKeyFingerprint(sk: Uint8Array): string {
  return createHash('sha256').update(joinKeyPublic(sk)).digest('hex').slice(0, 32);
}

function pad32(b: Buffer): Buffer {
  return b.length >= 32 ? b : Buffer.concat([Buffer.alloc(32 - b.length), b]);
}

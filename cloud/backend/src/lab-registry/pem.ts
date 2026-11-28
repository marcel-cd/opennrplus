// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createPublicKey, type KeyObject } from 'node:crypto';

/**
 * Parse a PEM-encoded SubjectPublicKeyInfo for a P-256 (secp256r1)
 * public key and return its 64-byte raw X||Y representation — the
 * form `node_registry.factory_pubkey` stores.
 *
 * Implementation goes through Node's built-in `createPublicKey` +
 * JWK export rather than walking ASN.1 by hand. That gives us the
 * raw coordinate ints; we concatenate and we're done.
 *
 * Throws `Error` (NestJS controllers translate to 400) on:
 *   - wrong curve (anything other than P-256)
 *   - missing or wrong-length coordinates (the JWK ought to be
 *     well-formed; this is belt-and-suspenders)
 */
export function parsePemPublicKeyToRawXY(pem: string): Uint8Array {
  let key: KeyObject;
  try {
    key = createPublicKey({ key: pem, format: 'pem' });
  } catch (err) {
    throw new Error(`factory_pubkey_pem parse failed: ${(err as Error).message}`);
  }
  if (key.asymmetricKeyType !== 'ec') {
    throw new Error(
      `factory_pubkey_pem: expected EC key, got ${key.asymmetricKeyType ?? 'unknown'}`,
    );
  }
  const jwk = key.export({ format: 'jwk' });
  if (jwk.crv !== 'P-256') {
    throw new Error(`factory_pubkey_pem: expected P-256 curve, got ${jwk.crv ?? 'unknown'}`);
  }
  if (typeof jwk.x !== 'string' || typeof jwk.y !== 'string') {
    throw new Error('factory_pubkey_pem: exported JWK missing x/y coordinates');
  }
  const x = b64UrlToBytes(jwk.x);
  const y = b64UrlToBytes(jwk.y);
  if (x.length !== 32 || y.length !== 32) {
    throw new Error(`factory_pubkey_pem: expected 32-byte X+Y, got X=${x.length} Y=${y.length}`);
  }
  const out = new Uint8Array(64);
  out.set(x, 0);
  out.set(y, 32);
  return out;
}

function b64UrlToBytes(s: string): Uint8Array {
  const pad = '='.repeat((4 - (s.length % 4)) % 4);
  const b64 = (s + pad).replace(/-/g, '+').replace(/_/g, '/');
  return new Uint8Array(Buffer.from(b64, 'base64'));
}

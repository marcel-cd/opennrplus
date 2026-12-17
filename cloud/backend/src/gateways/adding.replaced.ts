// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A gateway's board replaced by a new one (rule G1, J3): the rules without
 * a database. The new board takes the old one's network; the old board,
 * should it run again, would still run that network as its own — the same
 * keys and sink on the air twice. Its request is kept as `replaced` with
 * the Network ID the new board took, and a hello from it that still names
 * that network is answered REPLACED with a proof the old board checks
 * against the CA chain it pinned (gateway: cloud/enrol_pin.c), then drops
 * the network and makes one of its own. The proof is over the hello's own
 * nonce: one saved from an earlier answer proves nothing.
 */

import type { GatewayRequestRow } from '../db/schema/gateway-adding.js';
import type { AddRole } from './adding.network.js';

/** What the proof begins with: never the start of a DER structure the CA signs too. */
export const REPLACED_PROOF_TAG = 'onrp-replaced';
/** SHA-256 of the gateway's SubjectPublicKeyInfo (DER): its fingerprint in full. */
const FINGERPRINT_LEN = 32;
/** The random octets of every hello (HelloRequest.nonce); a hello without them gets no proof. */
export const REPLACED_NONCE_LEN = 16;

/**
 * The signed message, 65 octets: the ASCII text "onrp-replaced" (13) ||
 * the gateway's key fingerprint (32; `PkiService.keyFingerprint`, hex) ||
 * the Network ID (4, big endian) || the hello's nonce (16). Throws on a
 * fingerprint or a nonce of another length.
 */
export function replacedProofMessage(
  fingerprintHex: string,
  networkId: number,
  nonce: Uint8Array,
): Uint8Array<ArrayBuffer> {
  const fp = Buffer.from(fingerprintHex, 'hex');
  if (fp.length !== FINGERPRINT_LEN || fingerprintHex.length !== 2 * FINGERPRINT_LEN) {
    throw new Error('a key fingerprint is 32 octets');
  }
  if (nonce.length !== REPLACED_NONCE_LEN) throw new Error('a hello nonce is 16 octets');
  const tag = Buffer.from(REPLACED_PROOF_TAG, 'ascii');
  const m = Buffer.alloc(tag.length + FINGERPRINT_LEN + 4 + REPLACED_NONCE_LEN);
  tag.copy(m, 0);
  fp.copy(m, tag.length);
  m.writeUInt32BE(networkId >>> 0, tag.length + FINGERPRINT_LEN);
  m.set(nonce, tag.length + FINGERPRINT_LEN + 4);
  return new Uint8Array(m);
}

/** A hello of a replaced board that still runs the network the new board took. */
export function isReplacedHello(req: GatewayRequestRow | undefined, networkId: number): boolean {
  return (
    req?.state === 'replaced' &&
    req.replacedNetworkId != null &&
    req.replacedNetworkId !== 0 &&
    req.replacedNetworkId === networkId >>> 0
  );
}

/**
 * The Network ID the new board runs once added: as the owner its own (from
 * its hello), else the network's, which it follows or restores. null: not
 * known (the owner never reported it) — the old board is then told nothing.
 */
export function networkTaken(
  role: AddRole,
  ownNetworkId: number | null,
  networkRowId: number | null,
): number | null {
  const id = role === 'owner' ? ownNetworkId : networkRowId;
  return id ? id >>> 0 : null;
}

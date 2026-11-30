// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  decode as cborDecode,
  decodeSequence as cborDecodeSequence,
  encode as cborEncode,
} from 'cbor2';

/**
 * CBOR plaintexts inside the OSCORE payloads on `cojp` / `cojp_cmd`
 * (`doc/cloud/cojp.md`).
 *
 * Join_Request keeps text keys (it's tolerated as `{}` per RFC 9031
 * §8.4.1 — fields are diagnostic only).
 *
 * Join_Response uses integer keys — compact on the wire (every octet
 * rides in DECT NR+ segments to a pledge) and natural for zcbor-generated
 * decoders. The OpenNR+ map (task 3.2); a key number keeps its meaning
 * for good, the ones of the `_001` generation that fell away stay
 * reserved:
 *
 *   1  status            tstr  (always)
 *   2  mac_integrity_key bstr(16)  ok — MAC security mode 1 (TS 103 636-4 5.9.1)
 *   3  mac_cipher_key    bstr(16)  ok
 *   4  network_id        uint  ok — the 32-bit Network ID (-4 4.2.3.1)
 *   5  —                 reserved (was fleet_id)
 *   6  —                 reserved (was serial)
 *   7  —                 reserved (was tenant_id)
 *   8  issued_at         int   ok (unix seconds)
 *   9  —                 reserved (was expires_at; the keys do not expire)
 *   10 retry_after_s     uint  pending
 *   11 long_rd_id        uint  ok — the node's Long RD ID (-4 4.2.3.2)
 *   12 —                 reserved
 *   13 reason            tstr  optional, error responses only
 *   14 cfg               map   ok — configuration by unicast (C1):
 *                              { 1: report_interval_s uint }
 */

export interface JoinRequest {
  /** Leaf firmware version string. Diagnostic only. */
  firmwareVersion?: string;
  /** Number of times this Join_Request has been re-sent on the same SSN. */
  retryCount?: number;
}

/** What a joined node runs on (C1): more keys come with the network configuration (2.4). */
export interface JoinConfig {
  /** Seconds between its status reports. */
  reportIntervalS: number;
}

export interface JoinResponseOk {
  status: 'ok';
  /** MAC security mode 1 integrity key (TS 103 636-4 5.9.1.2). 16 bytes. */
  macIntegrityKey: Uint8Array;
  /** MAC security mode 1 cipher key (TS 103 636-4 5.9.1.3). 16 bytes. */
  macCipherKey: Uint8Array;
  /** The 32-bit DECT NR+ Network ID (TS 103 636-4 4.2.3.1). */
  networkId: number;
  /** The node's Long RD ID, unique in the network (TS 103 636-4 4.2.3.2). */
  longRdId: number;
  /** Unix seconds at issue. */
  issuedAt: number;
  cfg: JoinConfig;
}

export interface JoinResponsePending {
  status: 'pending';
  /** Suggested polling interval before the leaf retries. */
  retryAfterS: number;
}

export interface JoinResponseError {
  // `tenant_mismatch` is never sent with one network; still decoded.
  status: 'tenant_mismatch' | 'unknown_eui64' | 'blocked';
  /** Free-form, shown with the pending claim. */
  reason?: string;
}

export type JoinResponse = JoinResponseOk | JoinResponsePending | JoinResponseError;

// Canonical CBOR key numbers — wire contract, never renumber. 5, 6, 7,
// 9 and 12 are reserved (see the map above).
const K_STATUS = 1;
const K_MAC_INTEGRITY_KEY = 2;
const K_MAC_CIPHER_KEY = 3;
const K_NETWORK_ID = 4;
const K_ISSUED_AT = 8;
const K_RETRY_AFTER_S = 10;
const K_LONG_RD_ID = 11;
const K_REASON = 13;
const K_CFG = 14;
// Inside cfg.
const KC_REPORT_INTERVAL_S = 1;

/**
 * Decode a `JoinRequest` plaintext. Tolerant to:
 *   - missing optional fields (RFC 9031 §8.4.1: minimum is empty map);
 *   - trailing bytes after the first CBOR value (some leaf libraries
 *     pad the plaintext for alignment, which `cborDecode` rejects but
 *     `cborDecodeSequence` skips past).
 *
 * Throws only when the first CBOR value isn't a map at all.
 */
export function decodeJoinRequest(bytes: Uint8Array): JoinRequest {
  // decodeSequence yields the FIRST complete CBOR value and ignores
  // anything after it — exactly the semantics we want when the leaf's
  // plaintext might have trailing zero bytes from buffer reuse.
  const iter = cborDecodeSequence(bytes);
  const first = iter.next();
  if (first.done) throw new Error('JoinRequest plaintext empty');
  const raw = first.value;
  if (raw === null || typeof raw !== 'object' || Array.isArray(raw)) {
    throw new Error('JoinRequest must be a CBOR map');
  }
  const m = raw as Record<string, unknown>;
  const out: JoinRequest = {};
  if (typeof m.firmwareVersion === 'string') out.firmwareVersion = m.firmwareVersion;
  if (typeof m.retryCount === 'number') out.retryCount = m.retryCount;
  return out;
}

/**
 * Encode a `JoinResponse` as a CBOR map with integer keys per the
 * wire contract. The cloud emits every key required by the response's
 * `status` variant — no sparse maps, so the leaf's zcbor decoder can
 * be strict.
 */
export function encodeJoinResponse(resp: JoinResponse): Uint8Array {
  const m = new Map<number, unknown>();
  m.set(K_STATUS, resp.status);
  if (resp.status === 'ok') {
    m.set(K_MAC_INTEGRITY_KEY, toPlainBytes(resp.macIntegrityKey));
    m.set(K_MAC_CIPHER_KEY, toPlainBytes(resp.macCipherKey));
    m.set(K_NETWORK_ID, resp.networkId);
    m.set(K_ISSUED_AT, resp.issuedAt);
    m.set(K_LONG_RD_ID, resp.longRdId);
    m.set(K_CFG, new Map<number, unknown>([[KC_REPORT_INTERVAL_S, resp.cfg.reportIntervalS]]));
  } else if (resp.status === 'pending') {
    m.set(K_RETRY_AFTER_S, resp.retryAfterS);
  } else if (resp.reason) {
    m.set(K_REASON, resp.reason);
  }
  return cborEncode(m);
}

/**
 * Decode a `JoinResponse` — used by the tests and by any future cloud
 * tooling that needs to inspect what the leaf received. Accepts both
 * `Map` (the cbor2 default for integer-keyed maps) and plain-object
 * decodes for forward-compat with future encoder choices.
 */
export function decodeJoinResponse(bytes: Uint8Array): JoinResponse {
  const raw = cborDecode(bytes);
  const get = mapGetter(raw);
  const status = get(K_STATUS);
  if (status === 'ok') {
    const ok = {
      status: 'ok' as const,
      macIntegrityKey: asBytes(get(K_MAC_INTEGRITY_KEY), 'macIntegrityKey'),
      macCipherKey: asBytes(get(K_MAC_CIPHER_KEY), 'macCipherKey'),
      networkId: asUint(get(K_NETWORK_ID), 'networkId'),
      longRdId: asUint(get(K_LONG_RD_ID), 'longRdId'),
      issuedAt: asUint(get(K_ISSUED_AT), 'issuedAt'),
    };
    const cfg = mapGetter(get(K_CFG));
    return {
      ...ok,
      cfg: { reportIntervalS: asUint(cfg(KC_REPORT_INTERVAL_S), 'cfg.reportIntervalS') },
    };
  }
  if (status === 'pending') {
    return { status: 'pending', retryAfterS: asUint(get(K_RETRY_AFTER_S), 'retryAfterS') };
  }
  if (status === 'tenant_mismatch' || status === 'unknown_eui64' || status === 'blocked') {
    const out: JoinResponseError = { status };
    const reason = get(K_REASON);
    if (typeof reason === 'string') out.reason = reason;
    return out;
  }
  throw new Error(`unknown JoinResponse status: ${String(status)}`);
}

// ── internal helpers ──────────────────────────────────────────────

/**
 * Accessor over a decoded CBOR map. cbor2 returns `Map` for integer-
 * keyed maps and plain `Object` for text-keyed ones; this hides the
 * shape difference from callers.
 */
function mapGetter(raw: unknown): (key: number) => unknown {
  if (raw instanceof Map) {
    return (k) => raw.get(k);
  }
  if (raw !== null && typeof raw === 'object' && !Array.isArray(raw)) {
    const obj = raw as Record<string, unknown>;
    return (k) => obj[String(k)];
  }
  throw new Error('expected a CBOR map');
}

function asBytes(v: unknown, name: string): Uint8Array {
  if (v instanceof Uint8Array) return v;
  throw new Error(`${name}: expected CBOR bstr`);
}

function asUint(v: unknown, name: string): number {
  if (typeof v === 'number' && Number.isFinite(v) && v >= 0) return v;
  throw new Error(`${name}: expected non-negative integer`);
}

/** Same Buffer-vs-Uint8Array hazard as in oscore-codec — strip before encode. */
function toPlainBytes(b: Uint8Array): Uint8Array {
  if (!(b instanceof Buffer)) return b;
  const out = new Uint8Array(b.byteLength);
  out.set(b);
  return out;
}

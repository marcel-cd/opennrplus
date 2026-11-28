// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  decode as cborDecode,
  decodeSequence as cborDecodeSequence,
  encode as cborEncode,
} from 'cbor2';

/**
 * CBOR plaintexts inside the OSCORE payloads on `cojp` / `cojp_cmd`. Task
 * 3.2 replaces the Join_Response's interim fields (k1 / k2 / pan_id /
 * fleet_id / short_addr) with the OpenNR+ parameters; until then the map
 * stays as below.
 *
 * Join_Request keeps text keys (it's tolerated as `{}` per RFC 9031
 * §8.4.1 — fields are diagnostic only).
 *
 * Join_Response uses integer keys per the leaf-team wire contract —
 * compact on the wire and natural for zcbor-generated decoders. The
 * key-number → field-name map is canonical and never re-numbered:
 *
 *   1  status        tstr  (always)
 *   2  k1            bstr(16)  ok
 *   3  k2            bstr(16)  ok
 *   4  pan_id        uint  ok
 *   5  fleet_id      uint  ok
 *   6  serial        tstr  ok   — registry serial of the node
 *   7  tenant_id     bstr(16, UUID raw)  ok   — OpenNR+: the network id
 *   8  issued_at     int  ok (unix seconds)
 *   9  expires_at    int  ok (unix seconds, 0 = never)
 *   10 retry_after_s uint  pending
 *   11 short_addr    uint  ok
 *   12 slotframe     —     (deferred to v2; key reserved)
 *   13 reason        tstr  optional, error responses only
 */

export interface JoinRequest {
  /** Leaf firmware version string. Diagnostic only. */
  firmwareVersion?: string;
  /** Number of times this Join_Request has been re-sent on the same SSN. */
  retryCount?: number;
}

export interface JoinResponseOk {
  status: 'ok';
  /** Per-fleet EB MIC key. 16 bytes. */
  k1: Uint8Array;
  /** Per-fleet data ENC+MIC key. 16 bytes. */
  k2: Uint8Array;
  /** IEEE 802.15.4 PAN ID. */
  panId: number;
  /** Surrogate u32 fleet id. */
  fleetId: number;
  /** The node's registry serial (the wire identifier, no cloud-allocated code). */
  serial: string;
  /** Key 7: 16 raw UUID bytes; the network id (wire name tenant_id). */
  tenantId: Uint8Array;
  /** Unix seconds at issue. */
  issuedAt: number;
  /** Unix seconds at expiry; 0 = never. */
  expiresAt: number;
  /** Allocated IEEE short address. */
  shortAddr: number;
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

// Canonical CBOR key numbers — wire contract, never renumber.
const K_STATUS = 1;
const K_K1 = 2;
const K_K2 = 3;
const K_PAN_ID = 4;
const K_FLEET_ID = 5;
// Integer key 6 carries the leaf's factory-printed serial (was named
// device_code in earlier drafts; renamed in the architecture cleanup
// that dropped the separate cloud-allocated code).
const K_SERIAL = 6;
const K_TENANT_ID = 7;
const K_ISSUED_AT = 8;
const K_EXPIRES_AT = 9;
const K_RETRY_AFTER_S = 10;
const K_SHORT_ADDR = 11;
// K=12 reserved for slotframe (v2).
const K_REASON = 13;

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
    m.set(K_K1, toPlainBytes(resp.k1));
    m.set(K_K2, toPlainBytes(resp.k2));
    m.set(K_PAN_ID, resp.panId);
    m.set(K_FLEET_ID, resp.fleetId);
    m.set(K_SERIAL, resp.serial);
    m.set(K_TENANT_ID, toPlainBytes(resp.tenantId));
    m.set(K_ISSUED_AT, resp.issuedAt);
    m.set(K_EXPIRES_AT, resp.expiresAt);
    m.set(K_SHORT_ADDR, resp.shortAddr);
    // K_SLOTFRAME (12) reserved — deferred to v2.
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
    return {
      status: 'ok',
      k1: asBytes(get(K_K1), 'k1'),
      k2: asBytes(get(K_K2), 'k2'),
      panId: asUint(get(K_PAN_ID), 'panId'),
      fleetId: asUint(get(K_FLEET_ID), 'fleetId'),
      serial: asString(get(K_SERIAL), 'serial'),
      tenantId: asBytes(get(K_TENANT_ID), 'tenantId'),
      issuedAt: asUint(get(K_ISSUED_AT), 'issuedAt'),
      expiresAt: asUint(get(K_EXPIRES_AT), 'expiresAt'),
      shortAddr: asUint(get(K_SHORT_ADDR), 'shortAddr'),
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
  throw new Error('JoinResponse must be a CBOR map');
}

function asBytes(v: unknown, name: string): Uint8Array {
  if (v instanceof Uint8Array) return v;
  throw new Error(`${name}: expected CBOR bstr`);
}

function asUint(v: unknown, name: string): number {
  if (typeof v === 'number' && Number.isFinite(v) && v >= 0) return v;
  throw new Error(`${name}: expected non-negative integer`);
}

function asString(v: unknown, name: string): string {
  if (typeof v === 'string') return v;
  throw new Error(`${name}: expected string`);
}

/** Same Buffer-vs-Uint8Array hazard as in oscore-codec — strip before encode. */
function toPlainBytes(b: Uint8Array): Uint8Array {
  if (!(b instanceof Buffer)) return b;
  const out = new Uint8Array(b.byteLength);
  out.set(b);
  return out;
}

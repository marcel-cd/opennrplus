// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The fields of a node's frame as a gateway passes it on
// (GatewayDeviceFrame, proto/cloud-uplink_001.proto): what the gateway
// added about the way it came, the node's own Envelope, and the small
// conversions the uplinks' decode shares (encoding.ts).

import { onrp } from '../proto/generated/uplinks.js';
import type { GatewayLinkContext } from './uplink-types.js';

/** proto3 `optional`: protobufjs leaves an absent field null / undefined. */
export function present<T>(v: T | null | undefined): v is T {
  return v !== null && v !== undefined;
}

/**
 * What the gateway added to a node's frame; a field it left out stays out
 * (a gateway whose radio does not report hops and delay sends neither).
 */
export function linkContext(frame: onrp.cloud.IGatewayDeviceFrame): GatewayLinkContext {
  const ctx: GatewayLinkContext = {};
  if (frame.receivedAt) ctx.receivedAt = timestampToDate(frame.receivedAt);
  if (present(frame.meshRssiDbm)) ctx.meshRssiDbm = frame.meshRssiDbm;
  if (present(frame.meshLqi)) ctx.meshLqi = frame.meshLqi;
  if (present(frame.hopCount)) ctx.hopCount = frame.hopCount;
  if (present(frame.meshDelayMs)) ctx.meshDelayMs = frame.meshDelayMs;
  const eui = copyBytes(frame.upstreamNeighborEui64);
  if (eui) ctx.upstreamNeighborEui64 = eui;
  return ctx;
}

/** The node's own Envelope inside the frame. */
export function decodeMeshEnvelope(bytes: unknown): onrp.mesh.Envelope {
  const arr = asUint8Array(bytes);
  if (arr.length === 0) throw new Error('expected mesh_envelope bytes');
  return onrp.mesh.Envelope.decode(arr);
}

export function timestampToDate(
  ts: { seconds?: unknown; nanos?: number | null } | null | undefined,
): Date {
  // protobufjs decodes int64 seconds as a number when within
  // Number.MAX_SAFE_INTEGER (always true for wall-clock seconds), or
  // Long otherwise. Coerce defensively.
  const rawSec = ts?.seconds;
  const seconds = typeof rawSec === 'number' ? rawSec : Number(rawSec ?? 0);
  const nanos = ts?.nanos ?? 0;
  return new Date(seconds * 1000 + Math.floor(nanos / 1_000_000));
}

function copyBytes(b: unknown): Uint8Array | null {
  const arr = asUint8Array(b);
  if (arr.length === 0) return null;
  return new Uint8Array(arr);
}

function asUint8Array(b: unknown): Uint8Array {
  if (b instanceof Uint8Array) return b;
  if (b == null) return EMPTY_BYTES;
  // protobufjs may hand back a Buffer (Node) which is itself a
  // Uint8Array, or — when --no-comments-array bites — a plain
  // number[] in edge cases. Coerce defensively.
  if (Array.isArray(b)) return new Uint8Array(b as number[]);
  return EMPTY_BYTES;
}

const EMPTY_BYTES = new Uint8Array(0);

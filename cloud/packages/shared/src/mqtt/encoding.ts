// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// Protobuf decode of the uplinks (proto/cloud-uplink_001.proto, the `_001`
// wire). Every uplink carries the MQTT v5 content-type
// "application/x-protobuf".

import type { AirtimePolicyReport } from '../entities/network-config.js';
import { onrp } from '../proto/generated/uplinks.js';
import { decodeAirtime } from './airtime-uplink.js';
import {
  type DecodedJoinLog,
  type DecodedJoinNode,
  decodeJoinLog,
  decodeJoinNode,
  HOWS,
  type JoinHow,
} from './join-uplink.js';
import type { ParsedTopic } from './topics.js';

export const PROTOBUF_CONTENT_TYPE = 'application/x-protobuf';

/** True when an MQTT v5 content-type names protobuf; tolerates `; …` parameters. */
export function isProtobufContentType(ct: string | null | undefined): boolean {
  if (!ct) return false;
  const head = ct.split(';', 1)[0]?.trim().toLowerCase() ?? '';
  return head === PROTOBUF_CONTENT_TYPE;
}

// ── Adapters: mesh-raw values → friendly internal shape ────────────
//
// OnrpStatusReport carries raw readings (battery_mv, rssi_dbm); the
// cloud stores friendly values (0-100 % battery, 0-4 signal bars).

// Energizer L91 (2× AA Li-FeS2 in series): datasheet L91GL0618, 1 mA
// discharge profile, cell voltage doubled. [pack mV, %], descending.
const L91_PAIR: ReadonlyArray<readonly [number, number]> = [
  [3450, 100],
  [3424, 84],
  [3402, 69],
  [3382, 57],
  [3360, 51],
  [3344, 48],
  [3316, 45],
  [3204, 42],
  [3154, 39],
  [3122, 33],
  [3096, 27],
  [3054, 21],
  [3022, 15],
  [2978, 9],
  [2928, 5],
  [2842, 2],
  [2758, 1],
  [2400, 0],
];

/**
 * Battery level from the Energizer L91 curve in 10 % steps, rounded up (the
 * node-side battery_pct_from_mv, integer arithmetic included). An OpenNR+
 * node with another cell needs its own curve once its status message exists
 * (5.4).
 */
export function batteryPercentFromMv(mv: number): number {
  if (!Number.isFinite(mv)) return 0;
  const v = Math.trunc(mv);
  let pct = 0;
  if (v >= L91_PAIR[0]![0]) {
    pct = 100;
  } else {
    for (let i = 1; i < L91_PAIR.length; i++) {
      const [loMv, loP] = L91_PAIR[i]!;
      if (v < loMv) continue;
      const [hiMv, hiP] = L91_PAIR[i - 1]!;
      const span = hiMv - loMv;
      pct = loP + Math.floor(((v - loMv) * (hiP - loP) + Math.floor(span / 2)) / span);
      break;
    }
  }
  return Math.floor((pct + 9) / 10) * 10;
}

export function signalBarsFromRssi(dbm: number): number {
  // -90 dBm or weaker = 0 bars, -50 dBm or stronger = 4 bars.
  const FLOOR = -90;
  const CEIL = -50;
  if (!Number.isFinite(dbm)) return 0;
  if (dbm <= FLOOR) return 0;
  if (dbm >= CEIL) return 4;
  return Math.round(((dbm - FLOOR) / (CEIL - FLOOR)) * 4);
}

// ── Protobuf decode → internal shape ───────────────────────────────

export interface DecodedGatewayStatus {
  ts: Date;
  gatewayCode: string;
  firmware: string;
  uptimeSec: number;
  nodeCount: number;
  meshDepth: number;
  region?: string;
  // Compiled-in hardware-model code; 0 = unset (the registry's model applies).
  hwModel: number;
  /** Joining (plan 3.4d2): seconds left, 0 closed, -1 until closed. */
  joiningLeftSec: number;
  joiningHow?: JoinHow;
  /** Its airtime policies (plan 4.7), when this status carries them. */
  airtime?: AirtimePolicyReport[];
}

export interface DecodedGatewayEvent {
  ts: Date;
  type: 'boot' | 'ota_progress' | 'error';
  payload: Record<string, unknown>;
}

/** Gateway-added link context from `GatewayDeviceFrame`; any field may be absent. */
export interface GatewayLinkContext {
  /** Gateway wall-clock when the mesh frame arrived. */
  receivedAt?: Date;
  /** Last-hop signal at the gateway's radio, dBm. */
  meshRssiDbm?: number;
  /** Last-hop link quality indicator, 0-255. */
  meshLqi?: number;
  /** Hops from the node to the gateway; 1 = direct child. */
  hopCount?: number;
  /** EUI-64 of the upstream neighbour, 8 bytes. */
  upstreamNeighborEui64?: Uint8Array;
}

export interface DecodedDeviceStatus {
  ts: Date;
  deviceCode?: string;
  battery: number;
  signal: number;
  firmware: string;
  meshDepth?: number;
  /** Adaptive TX power toward the parent, dBm (proto3: absent = 0). */
  txPowerToParentDbm: number;
  /** Path loss to the parent, dB. */
  parentPathLossDb: number;
  /** Power of the node's ACKs and broadcasts, dBm. */
  ackBroadcastTxPowerDbm: number;
  gatewayContext: GatewayLinkContext;
}

/** The demo node's sensors (OnrpSensorReport, plan 5.4); absent: not read. */
export interface DecodedSensorReport {
  ts: Date;
  temperatureCc?: number;
  humidityCpct?: number;
  pressurePa?: number;
  gasOhm?: number;
  batteryMv?: number;
  charging?: boolean;
  uptimeSec: number;
}

/** A button press or motion at the node (OnrpNodeEvent, plan 5.4). */
export interface DecodedNodeEvent {
  ts: Date;
  kind: 'button' | 'motion';
  uptimeSec: number;
}

export type DecodedUplink =
  | { kind: 'gw/status'; data: DecodedGatewayStatus }
  | { kind: 'gw/event'; data: DecodedGatewayEvent }
  | { kind: 'dev/status'; data: DecodedDeviceStatus }
  | { kind: 'dev/sensor'; data: DecodedSensorReport }
  | { kind: 'dev/node-event'; data: DecodedNodeEvent }
  | { kind: 'gw/join-node'; data: DecodedJoinNode }
  | { kind: 'gw/join-log'; data: DecodedJoinLog };

/** 0xFFFFFFFF on the wire is "until closed". */
function joiningLeft(s: number): number {
  return s === 0xffffffff ? -1 : s;
}

/**
 * Decode an `onrp.cloud.UplinkEnvelope` against its topic. Throws on a
 * shape / topic mismatch. Node events (`dev/<eui>/event`) have no OpenNR+
 * message yet (task 5.4) and throw too.
 */
export function decodeProtobufUplink(topic: ParsedTopic, payload: Uint8Array): DecodedUplink {
  const env = onrp.cloud.UplinkEnvelope.decode(payload);
  const ts = timestampToDate(env.ts);
  const gatewayCode = env.gatewayCode || topic.gatewayCode;

  if (topic.kind === 'gw' && topic.leaf === 'status') {
    const s = env.gatewayStatus;
    if (!s) throw new Error('expected gateway_status payload');
    return {
      kind: 'gw/status',
      data: {
        ts,
        gatewayCode,
        firmware: s.firmware ?? '',
        uptimeSec: s.uptimeSec ?? 0,
        nodeCount: s.nodeCount ?? 0,
        meshDepth: s.meshDepth ?? 0,
        hwModel: s.hwModel ?? 0,
        joiningLeftSec: joiningLeft(s.joiningLeftS ?? 0),
        ...(HOWS[s.joiningHow ?? 0] ? { joiningHow: HOWS[s.joiningHow ?? 0] } : {}),
        ...(s.region ? { region: s.region } : {}),
        ...(s.airtime ? { airtime: decodeAirtime(s.airtime) } : {}),
      },
    };
  }

  if (topic.kind === 'gw' && topic.leaf === 'event') {
    const e = env.gatewayEvent;
    if (!e) throw new Error('expected gateway_event payload');
    const type = e.type ?? onrp.cloud.GatewayEvent.Type.TYPE_UNSPECIFIED;
    if (type === onrp.cloud.GatewayEvent.Type.TYPE_UNSPECIFIED) {
      throw new Error('gateway_event.type must not be TYPE_UNSPECIFIED');
    }
    return {
      kind: 'gw/event',
      data: {
        ts,
        type: gatewayEventTypeToString(type),
        payload: decodeOpaquePayload(e.payload),
      },
    };
  }

  if (topic.kind === 'dev' && topic.leaf === 'status') {
    const frame = env.deviceFrame;
    if (!frame) throw new Error('expected device_frame payload');
    const mesh = decodeMeshEnvelope(frame.meshEnvelope);
    if (mesh.onrpSensorReport) {
      return { kind: 'dev/sensor', data: decodeSensorReport(mesh.onrpSensorReport, ts) };
    }
    const report = mesh.onrpStatusReport;
    if (!report) throw new Error('expected onrp_status_report inside mesh envelope');
    const deviceCode = frame.deviceCode || undefined;
    return {
      kind: 'dev/status',
      data: {
        ts,
        ...(deviceCode ? { deviceCode } : {}),
        battery: batteryPercentFromMv(report.batteryMv ?? 0),
        signal: signalBarsFromRssi(report.rssiDbm ?? -100),
        firmware: report.firmwareVersion ?? '',
        ...(report.meshDepth != null ? { meshDepth: report.meshDepth } : {}),
        txPowerToParentDbm: report.txPowerToParentDbm ?? 0,
        parentPathLossDb: report.parentPathLossDb ?? 0,
        ackBroadcastTxPowerDbm: report.ackBroadcastTxPowerDbm ?? 0,
        gatewayContext: extractGatewayContext(frame),
      },
    };
  }

  if (topic.kind === 'dev' && topic.leaf === 'event') {
    const frame = env.deviceFrame;
    if (!frame) throw new Error('expected device_frame payload');
    const ev = decodeMeshEnvelope(frame.meshEnvelope).onrpNodeEvent;
    if (!ev) throw new Error('expected onrp_node_event inside mesh envelope');
    const kind = NODE_EVENT_KINDS[ev.kind ?? 0];
    if (!kind) throw new Error(`onrp_node_event.kind ${ev.kind} unknown`);
    return { kind: 'dev/node-event', data: { ts, kind, uptimeSec: ev.uptimeS ?? 0 } };
  }

  if (topic.kind === 'gw' && topic.leaf === 'join') {
    if (env.joinNode) return { kind: 'gw/join-node', data: decodeJoinNode(env.joinNode, ts) };
    if (env.joinLog) return { kind: 'gw/join-log', data: decodeJoinLog(env.joinLog, ts) };
    throw new Error('expected join_node or join_log payload');
  }

  throw new Error(`topic axis ${topic.kind}/${topic.leaf} has no protobuf decoder`);
}

// ── Internal helpers ───────────────────────────────────────────────

const NODE_EVENT_KINDS: Record<number, DecodedNodeEvent['kind']> = {
  [onrp.mesh.OnrpNodeEvent.Kind.KIND_BUTTON]: 'button',
  [onrp.mesh.OnrpNodeEvent.Kind.KIND_MOTION]: 'motion',
};

/** proto3 `optional`: protobufjs leaves an absent field null / undefined. */
function present<T>(v: T | null | undefined): v is T {
  return v !== null && v !== undefined;
}

function decodeSensorReport(r: onrp.mesh.IOnrpSensorReport, ts: Date): DecodedSensorReport {
  return {
    ts,
    ...(present(r.temperatureCc) ? { temperatureCc: r.temperatureCc } : {}),
    ...(present(r.humidityCpct) ? { humidityCpct: r.humidityCpct } : {}),
    ...(present(r.pressurePa) ? { pressurePa: r.pressurePa } : {}),
    ...(present(r.gasOhm) ? { gasOhm: r.gasOhm } : {}),
    ...(present(r.batteryMv) ? { batteryMv: r.batteryMv } : {}),
    ...(present(r.charging) ? { charging: r.charging } : {}),
    uptimeSec: r.uptimeS ?? 0,
  };
}

function decodeMeshEnvelope(bytes: unknown): onrp.mesh.Envelope {
  const arr = asUint8Array(bytes);
  if (arr.length === 0) throw new Error('expected mesh_envelope bytes');
  return onrp.mesh.Envelope.decode(arr);
}

function extractGatewayContext(frame: onrp.cloud.IGatewayDeviceFrame): GatewayLinkContext {
  const ctx: GatewayLinkContext = {};
  if (frame.receivedAt) ctx.receivedAt = timestampToDate(frame.receivedAt);
  if (frame.meshRssiDbm != null) ctx.meshRssiDbm = frame.meshRssiDbm;
  if (frame.meshLqi != null) ctx.meshLqi = frame.meshLqi;
  if (frame.hopCount != null) ctx.hopCount = frame.hopCount;
  const eui = copyBytes(frame.upstreamNeighborEui64);
  if (eui) ctx.upstreamNeighborEui64 = eui;
  return ctx;
}

function timestampToDate(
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

function gatewayEventTypeToString(t: onrp.cloud.GatewayEvent.Type): DecodedGatewayEvent['type'] {
  switch (t) {
    case onrp.cloud.GatewayEvent.Type.TYPE_BOOT:
      return 'boot';
    case onrp.cloud.GatewayEvent.Type.TYPE_OTA_PROGRESS:
      return 'ota_progress';
    case onrp.cloud.GatewayEvent.Type.TYPE_ERROR:
      return 'error';
    default:
      throw new Error(`unknown gateway_event.type=${t}`);
  }
}

// Gateway-event payload is opaque bytes per the proto contract — but
// the firmware convention is to ship a small JSON object inside (e.g.
// `{firmware, reason}` for boot events). Try UTF-8 + JSON-decode and
// return the structured shape so audit rows / UI display the keys
// directly; fall back to `{ rawHex }` only if the bytes don't decode.
function decodeOpaquePayload(bytes: unknown): Record<string, unknown> {
  const arr = asUint8Array(bytes);
  if (arr.length === 0) return {};
  try {
    const text = new TextDecoder('utf-8', { fatal: true }).decode(arr);
    const parsed: unknown = JSON.parse(text);
    if (parsed !== null && typeof parsed === 'object' && !Array.isArray(parsed)) {
      return parsed as Record<string, unknown>;
    }
    return { value: parsed };
  } catch {
    return { rawHex: bytesToHex(arr) };
  }
}

// `TextDecoder` is a WHATWG global available in both modern browsers
// and Node ≥ 11, but it's not in TypeScript's ES2023 lib. Declare the
// narrow surface we use so @opennrplus/shared stays runtime-neutral without
// pulling in DOM or @types/node.
declare const TextDecoder: {
  new (
    label?: string,
    options?: { fatal?: boolean; ignoreBOM?: boolean },
  ): { decode(input: Uint8Array): string };
};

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

function bytesToHex(arr: Uint8Array): string {
  return Array.from(arr, (b) => b.toString(16).padStart(2, '0')).join('');
}

const EMPTY_BYTES = new Uint8Array(0);

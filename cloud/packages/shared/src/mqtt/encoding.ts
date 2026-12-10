// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// Protobuf decode of the uplinks (proto/cloud-uplink_001.proto, the `_001`
// wire). Every uplink carries the MQTT v5 content-type
// "application/x-protobuf".

import { onrp } from '../proto/generated/uplinks.js';
import { decodeAirtime } from './airtime-uplink.js';
import { decodeDiagReport, decodeGatewayDiag } from './diag-uplink.js';
import { decodeOpaquePayload, gatewayEventTypeToString } from './gateway-event-uplink.js';
import { decodeJoinLog, decodeJoinNode, HOWS } from './join-uplink.js';
import { batteryPercentFromMv, signalBarsFromRssi } from './readings.js';
import { decodeGatewaySettings } from './settings-uplink.js';
import type { ParsedTopic } from './topics.js';
import type {
  DecodedNodeEvent,
  DecodedSensorReport,
  DecodedUplink,
  GatewayLinkContext,
} from './uplink-types.js';

export { batteryPercentFromMv, signalBarsFromRssi } from './readings.js';
export type * from './uplink-types.js';

export const PROTOBUF_CONTENT_TYPE = 'application/x-protobuf';

/** True when an MQTT v5 content-type names protobuf; tolerates `; …` parameters. */
export function isProtobufContentType(ct: string | null | undefined): boolean {
  if (!ct) return false;
  const head = ct.split(';', 1)[0]?.trim().toLowerCase() ?? '';
  return head === PROTOBUF_CONTENT_TYPE;
}

const UPDATE_STATES = [
  null,
  'receiving',
  'waiting',
  'has_file',
  'installing',
  'failed',
  'not_in',
] as const;
const UPDATE_REASONS = [
  null,
  'no_key',
  'wrong_key',
  'bad_image',
  'no_room',
  'flash_error',
] as const;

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
    if (mesh.onrpDiag)
      return { kind: 'dev/diag', data: decodeDiagReport(mesh.onrpDiag, ts, 'node') };
    if (mesh.onrpNodeInfo) {
      const i = mesh.onrpNodeInfo;
      return {
        kind: 'dev/info',
        data: {
          ts,
          hwModel: i.hwModel ?? 0,
          firmware: i.firmware ?? '',
          ...(i.build ? { build: i.build } : {}),
        },
      };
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
        // Absent when not filled in: the device keeps the one its info gave.
        ...(report.firmwareVersion ? { firmware: report.firmwareVersion } : {}),
        ...(report.meshDepth != null ? { meshDepth: report.meshDepth } : {}),
        txPowerToParentDbm: report.txPowerToParentDbm ?? 0,
        parentPathLossDb: report.parentPathLossDb ?? 0,
        ackBroadcastTxPowerDbm: report.ackBroadcastTxPowerDbm ?? 0,
        gatewayContext: extractGatewayContext(frame),
      },
    };
  }

  if (topic.kind === 'dev' && topic.leaf === 'update') {
    const u = env.nodeUpdate;
    if (!u) throw new Error('expected node_update payload');
    const state = UPDATE_STATES[u.state ?? 0];
    if (!state) throw new Error(`node_update.state ${u.state} unknown`);
    const reason = UPDATE_REASONS[u.reason ?? 0];
    return {
      kind: 'dev/update',
      data: {
        ts,
        processId: u.processId ?? 0,
        imageId: u.imageId ?? 0,
        state,
        percent: Math.min(u.percent ?? 0, 100),
        forThisNode: u.forThisNode ?? false,
        ...(reason ? { reason } : {}),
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
    const outbox =
      ev.outboxEpoch && ev.seq ? { outbox: { epoch: ev.outboxEpoch >>> 0, seq: ev.seq } } : {};
    return {
      kind: 'dev/node-event',
      data: {
        ts,
        kind,
        uptimeSec: ev.uptimeS ?? 0,
        ...outbox,
        ...(present(ev.ageS) ? { ageSec: ev.ageS } : {}),
      },
    };
  }

  if (topic.kind === 'dev' && topic.leaf === 'app') {
    const frame = env.deviceFrame;
    if (!frame?.appMessage?.length) throw new Error('expected device_frame.app_message');
    return { kind: 'dev/app', data: { ts, message: frame.appMessage } };
  }

  if (topic.kind === 'gw' && topic.leaf === 'diag') {
    if (!env.gatewayDiag) throw new Error('expected gateway_diag payload');
    return { kind: 'gw/diag', data: decodeGatewayDiag(env.gatewayDiag, ts) };
  }

  if (topic.kind === 'gw' && topic.leaf === 'settings') {
    if (!env.gatewaySettings) throw new Error('expected gateway_settings payload');
    return { kind: 'gw/settings', data: { ...decodeGatewaySettings(env.gatewaySettings), ts } };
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
    ...(present(r.outboxPending) ? { outboxPending: r.outboxPending } : {}),
    ...(present(r.outboxLost) ? { outboxLost: r.outboxLost } : {}),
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

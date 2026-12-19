// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type {
  DecodedNodeEvent,
  DecodedUplink,
  GatewayLinkContext,
} from '@opennrplus/shared/mqtt/encoding';

/**
 * Flatten a decoded uplink to the JSON shape the Zod validators take
 * (dates as ISO strings, link context threaded separately). Exported for
 * the spec.
 */
export function decodedToRaw(decoded: DecodedUplink): Record<string, unknown> {
  const { ts } = decoded.data;
  if (decoded.kind === 'gw/status') {
    const d = decoded.data;
    return {
      ts: ts.toISOString(),
      gatewayCode: d.gatewayCode,
      firmware: d.firmware,
      ...(d.radioFirmware ? { radioFirmware: d.radioFirmware } : {}),
      uptimeSec: d.uptimeSec,
      nodeCount: d.nodeCount,
      meshDepth: d.meshDepth,
      hwModel: d.hwModel,
      joiningLeftSec: d.joiningLeftSec,
      ...(d.joiningHow ? { joiningHow: d.joiningHow } : {}),
      ...(d.region != null ? { region: d.region } : {}),
      ...(d.airtime ? { airtime: d.airtime } : {}),
    };
  }
  if (decoded.kind === 'gw/event') {
    return { ts: ts.toISOString(), type: decoded.data.type, payload: decoded.data.payload };
  }
  if (
    decoded.kind === 'gw/diag' ||
    decoded.kind === 'dev/diag' ||
    decoded.kind === 'gw/settings' ||
    decoded.kind === 'gw/join-node' ||
    decoded.kind === 'gw/join-log' ||
    decoded.kind === 'dev/sensor' ||
    decoded.kind === 'dev/info' ||
    decoded.kind === 'dev/update' ||
    decoded.kind === 'dev/node-event' ||
    decoded.kind === 'dev/app' ||
    decoded.kind === 'dev/sent' ||
    decoded.kind === 'gw/peer-message' ||
    decoded.kind === 'gw/peer-word' ||
    decoded.kind === 'network/state'
  ) {
    return { ...decoded.data, ts: ts.toISOString() };
  }
  const d = decoded.data;
  return {
    ts: ts.toISOString(),
    ...(d.deviceCode ? { deviceCode: d.deviceCode } : {}),
    battery: d.battery,
    signal: d.signal,
    ...(d.firmware ? { firmware: d.firmware } : {}),
    ...(d.meshDepth != null ? { meshDepth: d.meshDepth } : {}),
    txPowerToParentDbm: d.txPowerToParentDbm,
    parentPathLossDb: d.parentPathLossDb,
    ackBroadcastTxPowerDbm: d.ackBroadcastTxPowerDbm,
  };
}

// Gateway-added link quality as typed telemetry columns; NULL when omitted.
export function meshFromContext(ctx: GatewayLinkContext): {
  rssiDbm: number | null;
  lqi: number | null;
  hopCount: number | null;
  delayMs: number | null;
  parentEui64: string | null;
} {
  return {
    rssiDbm: ctx.meshRssiDbm ?? null,
    lqi: ctx.meshLqi ?? null,
    hopCount: ctx.hopCount ?? null,
    delayMs: ctx.meshDelayMs ?? null,
    parentEui64: ctx.upstreamNeighborEui64
      ? Array.from(ctx.upstreamNeighborEui64, (b) => b.toString(16).padStart(2, '0')).join(':')
      : null,
  };
}

/**
 * The way of a node's last message for its `devices` row: the hops and the
 * delay its gateway told, NULL what it did not tell — a message without
 * them clears the ones of the message before.
 */
export function lastMessageWay(ctx: GatewayLinkContext = {}): {
  lastHopCount: number | null;
  lastDelayMs: number | null;
} {
  return { lastHopCount: ctx.hopCount ?? null, lastDelayMs: ctx.meshDelayMs ?? null };
}

/**
 * When an event happened: the frame's time less the age the node gave.
 * An event from the outbox without an age — the node restarted between
 * the event and sending it — has no known time; the frame's time (its
 * arrival) stands in. One that is not from an outbox was sent at once:
 * the frame's time is its own.
 */
export function eventTime(e: Pick<DecodedNodeEvent, 'ts' | 'ageSec' | 'outbox'>): {
  ts: Date;
  timeKnown: boolean;
} {
  if (e.ageSec != null) return { ts: new Date(e.ts.getTime() - e.ageSec * 1000), timeKnown: true };
  return { ts: e.ts, timeKnown: !e.outbox };
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DecodedUplink, GatewayLinkContext } from '@opennrplus/shared/mqtt/encoding';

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
    decoded.kind === 'dev/app'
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
  parentEui64: string | null;
} {
  return {
    rssiDbm: ctx.meshRssiDbm ?? null,
    lqi: ctx.meshLqi ?? null,
    hopCount: ctx.hopCount ?? null,
    parentEui64: ctx.upstreamNeighborEui64
      ? Array.from(ctx.upstreamNeighborEui64, (b) => b.toString(16).padStart(2, '0')).join(':')
      : null,
  };
}

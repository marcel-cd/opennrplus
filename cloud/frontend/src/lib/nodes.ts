// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  type Device,
  GATEWAY_ONLINE_THRESHOLD_MS,
  type Gateway,
  hwModelLabel,
  type NetworkConfigView,
  type NetworkSettingsView,
  type NodeRegistryEntry,
} from '@opennrplus/shared';

/**
 * A node as the UI shows it: its `devices` row (the API's name) and its
 * registry entry — the gateway it joined through, its Long RD ID, how it
 * got in. A device's code is its EUI-64 in hex or its serial.
 */
export interface NodeView {
  device: Device;
  reg: NodeRegistryEntry | undefined;
  name: string;
  model: string;
  eui64: string | null;
}

export function nodeViews(devices: Device[] = [], reg: NodeRegistryEntry[] = []): NodeView[] {
  return devices.map((d) => {
    const r = reg.find((e) => e.eui64 === d.code || (e.serial != null && e.serial === d.code));
    return {
      device: d,
      reg: r,
      name: d.name ?? r?.serial ?? d.code,
      model: modelName(d.hwModel ?? r?.hwModel ?? null),
      eui64: r?.eui64 ?? (/^[0-9a-f]{16}$/.test(d.code) ? d.code : null),
    };
  });
}

/** How often the nodes report: the operator's, else the settings file's. */
export function reportIntervalS(c?: NetworkConfigView, s?: NetworkSettingsView): number {
  return c?.reportIntervalS ?? s?.app?.value.reportIntervalS ?? 60;
}

/**
 * The gateway a node's data comes through: the one its last report came
 * by, before its first report the one that admitted it (the API's
 * `servedByGatewayId`; a pushed row has only the first, so the registry's
 * `admittedBy` stands in).
 */
export function servingGateway(
  n: Pick<NodeView, 'device' | 'reg'>,
  gateways: Gateway[],
): Gateway | undefined {
  const id = n.device.servedByGatewayId;
  return (
    (id ? gateways.find((g) => g.id === id) : undefined) ??
    gateways.find((g) => g.code === n.reg?.admittedBy)
  );
}

/** The joined nodes whose data comes through each gateway, by its id. */
export function nodesThrough(nodes: NodeView[], gateways: Gateway[]): Map<string, number> {
  const out = new Map<string, number>();
  for (const n of nodes) {
    if (n.reg?.claimState !== 'committed') continue;
    const g = servingGateway(n, gateways);
    if (g) out.set(g.id, (out.get(g.id) ?? 0) + 1);
  }
  return out;
}

export function gatewayOnline(g: Gateway): boolean {
  return (
    !!g.lastSeenAt && Date.now() - new Date(g.lastSeenAt).getTime() < GATEWAY_ONLINE_THRESHOLD_MS
  );
}

export function gatewayName(g: Gateway | undefined): string {
  return g ? (g.name ?? g.code) : '—';
}

export const JOIN_HOW: Record<string, string> = {
  local: 'at the gateway',
  remote: 'approved here',
  known: 'registered beforehand',
};

/** "Thingy:91 X (nRF9151)" of "Node-Thingy91X — Thingy:91 X (nRF9151)". */
export function modelName(code: number | null | undefined): string {
  const l = hwModelLabel(code);
  return l.split(' — ')[1] ?? l;
}

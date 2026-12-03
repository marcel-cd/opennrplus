// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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
import { appValue } from './airtime.js';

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
  return c?.reportIntervalS ?? appValue(s, 'report_interval_s') ?? 60;
}

/** Reporting: heard within 3 report intervals (Problems uses the same). */
export function nodeReporting(d: Device, intervalS: number): boolean {
  return !!d.lastSeenAt && Date.now() - new Date(d.lastSeenAt).getTime() < 3 * intervalS * 1000;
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

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, DiagnosticsState } from '@opennrplus/shared';

/**
 * Reading the live diagnostics (plan 6.3b; proto/diagnostics_001.proto,
 * doc/stack/diagnostics.org): the sections as the stack names them, in
 * the stack's units — RSSI in 0.5 dB, SNR in 0.25 dB, time corrections in
 * the modem's 69.12 MHz ticks.
 */
export type Section = Record<string, unknown>;

export function nodeLive(s: DiagnosticsState | undefined, deviceId: string) {
  return s?.live.find((e) => e.source === 'node' && e.deviceId === deviceId);
}

export function radioLive(s: DiagnosticsState | undefined, gatewayId: string) {
  return s?.live.find((e) => e.source === 'radio' && e.gatewayId === gatewayId);
}

export function hostLive(s: DiagnosticsState | undefined, gatewayId: string) {
  return s?.live.find((e) => e.source === 'host' && e.gatewayId === gatewayId);
}

/** The radio's view of a node: its `child` section (by Long RD ID). */
export function childOf(radio: DiagLive | undefined, longRdId: number | null | undefined) {
  if (!radio || longRdId == null) return undefined;
  return radio.children.find((c) => c.longId === longRdId) as Section | undefined;
}

export function sec(e: DiagLive | undefined, name: string): Section | undefined {
  return e?.sections[name] as Section | undefined;
}

export function num(o: Section | undefined, k: string): number | null {
  const v = o?.[k];
  return typeof v === 'number' ? v : null;
}

export function bool(o: Section | undefined, k: string): boolean | null {
  const v = o?.[k];
  return typeof v === 'boolean' ? v : null;
}

export function str(o: Section | undefined, k: string): string | null {
  const v = o?.[k];
  return typeof v === 'string' && v !== '' ? v : null;
}

export function obj(o: Section | undefined, k: string): Section | undefined {
  const v = o?.[k];
  return v && typeof v === 'object' ? (v as Section) : undefined;
}

/** RSSI-2 in 0.5 dB steps to dBm; 0 means none heard yet. */
export function dbm(rssi2: number | null): string {
  return rssi2 == null || rssi2 === 0 ? '—' : `${(rssi2 / 2).toFixed(1)} dBm`;
}

/** SNR in 0.25 dB steps. */
export function snrDb(q: number | null): string {
  return q == null ? '—' : `${Math.round(q / 4)} dB`;
}

/** Modem ticks (69.12 MHz) to µs. */
export function ticksUs(t: number | null): string {
  return t == null ? '—' : `${((t / 69.12) * 1).toFixed(2)} µs`;
}

/** enum onrp_mac_state (TS 103 636-4 5.1, 5.2). */
const MAC_STATE = [
  'Stopped',
  'Choosing a channel',
  'Sending beacons',
  'Searching for a gateway',
  'Waiting for its cluster beacon',
  'In sync',
];
export const macState = (n: number | null) => (n == null ? '—' : (MAC_STATE[n] ?? `state ${n}`));

/** enum onrp_mac_assoc_state (5.3, 5.8). */
const ASSOC = [
  'Not associated',
  'Waiting to ask (random access)',
  'Asked, waiting for the answer',
  'Associated',
  'Refused, waiting before it asks again',
  'Leaving',
];
export const assocState = (n: number | null) => (n == null ? '—' : (ASSOC[n] ?? `state ${n}`));

/** Zephyr hwinfo reset cause bits. */
const RESET_BITS = [
  'pin',
  'software',
  'brownout',
  'power-on',
  'watchdog',
  'debug',
  'security',
  'low-power wake',
  'CPU lockup',
  'parity',
  'PLL',
  'clock',
  'hardware',
  'user',
  'temperature',
];
export function resetCause(n: number | null): string {
  if (n == null) return '—';
  const out = RESET_BITS.filter((_, i) => n & (1 << i));
  return out.length ? out.join(' and ') : 'unknown';
}

/** esp_reset_reason_t, the gateway host. */
const ESP_RESET = [
  'unknown',
  'power-on',
  'external pin',
  'software',
  'crash',
  'interrupt watchdog',
  'task watchdog',
  'watchdog',
  'deep sleep',
  'brownout',
  'SDIO',
];
export const hostReset = (n: number | null) => (n == null ? '—' : (ESP_RESET[n] ?? `${n}`));

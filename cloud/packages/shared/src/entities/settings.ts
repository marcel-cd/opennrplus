// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import type { NetworkConfigChange } from './network-config.js';

/**
 * What a gateway was built with (plan 4.10b, doc/stack/settings.org;
 * proto/settings_001.proto): its settings file, the network's fixed
 * settings, and every key the cloud may set with the file's value, the
 * running one and its safe range. The cloud keeps no copy of the keys:
 * it shows these and checks the operator's changes against them.
 */
export const SettingsFixed = z.object({
  mcs: z.number().int(),
  partLen: z.number().int(),
  door: z.number().int(),
  security: z.number().int(),
  rxMaxLen: z.number().int(),
  sduMax: z.number().int(),
  txBufs: z.number().int(),
  rxBufs: z.number().int(),
});
export type SettingsFixed = z.infer<typeof SettingsFixed>;

export const SettingKey = z.object({
  name: z.string().min(1).max(48),
  initial: z.number().int(),
  value: z.number().int(),
  min: z.number().int(),
  max: z.number().int(),
  // A key with coded values: only these.
  allowed: z.array(z.number().int()),
});
export type SettingKey = z.infer<typeof SettingKey>;

/** One gateway's report (gw/settings). */
export const GatewaySettingsReport = z.object({
  confName: z.string(),
  hostConfName: z.string(),
  fixed: SettingsFixed.nullable(),
  keys: z.array(SettingKey),
  app: z.array(SettingKey),
});
export type GatewaySettingsReport = z.infer<typeof GatewaySettingsReport>;

/**
 * The network's settings: the reports of its gateways. They should all
 * have been built with one file; `mismatch` names what differs (then the
 * first gateway's count, in sort order).
 */
export const NetworkSettingsView = z.object({
  gateways: z.array(
    z.object({
      code: z.string(),
      confName: z.string(),
      hostConfName: z.string(),
      reportedAt: z.coerce.date().nullable(),
    }),
  ),
  fixed: SettingsFixed.nullable(),
  keys: z.array(SettingKey),
  app: z.array(SettingKey),
  mismatch: z.array(z.string()),
});
export type NetworkSettingsView = z.infer<typeof NetworkSettingsView>;

/** Why a value does not fit a key, or null. */
export function settingProblem(k: SettingKey, value: number): string | null {
  if (!Number.isInteger(value)) return `${k.name}: not a whole number`;
  if (k.allowed.length > 0 && !k.allowed.includes(value)) {
    return `${k.name}: one of ${k.allowed.join(', ')}`;
  }
  if (value < k.min || value > k.max) return `${k.name}: ${k.min}..${k.max}`;
  return null;
}

/** The keys the operator sets through fields of their own, not `mac`. */
export const CHANNEL_KEY = 'radio.channel';
export const REPORT_INTERVAL_KEY = 'report_interval_s';

/**
 * What in a change does not fit the network's settings: a key its
 * gateways do not know, a value out of its safe range or codes. Empty: it
 * fits. Null values (back to the file's) always fit.
 */
export function changeProblems(view: NetworkSettingsView, change: NetworkConfigChange): string[] {
  const keys = new Map(view.keys.map((k) => [k.name, k]));
  const app = new Map(view.app.map((k) => [k.name, k]));
  const out: string[] = [];
  const one = (k: SettingKey | undefined, name: string, value: number | null | undefined) => {
    if (value == null) return;
    if (!k) out.push(`${name}: no key of the network's gateways`);
    else {
      const p = settingProblem(k, value);
      if (p) out.push(p);
    }
  };
  for (const [name, value] of Object.entries(change.mac ?? {})) {
    if (name === CHANNEL_KEY) out.push(`${name}: set the network's channel`);
    else one(keys.get(name), name, value);
  }
  one(keys.get(CHANNEL_KEY), CHANNEL_KEY, change.channel);
  one(app.get(REPORT_INTERVAL_KEY), REPORT_INTERVAL_KEY, change.reportIntervalS);
  return out;
}

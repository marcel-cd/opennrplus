// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { type MacConfig, MacConfigJson, macApply, macField } from './mac-config.js';
import type { NetworkConfigChange } from './network-config.js';

/**
 * What a gateway was built with (doc/stack/settings.org;
 * proto/settings_001.proto): its settings file, the network's fixed
 * settings, and every setting the cloud may change — the MAC's as whole
 * onrp.cfg.MacConfig messages (the file's, the running, the safe range),
 * the apps' as onrp.settings.AppConfig. The cloud keeps no copy: it shows
 * these and checks the operator's changes against them. Settings are named
 * and numbered by the protobuf, never by strings on a link (rule C2).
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

const AppConfigJson = z.object({
  reportIntervalS: z.number().int().nullable().optional(),
  diagIntervalS: z.number().int().nullable().optional(),
});

/** The values of the MAC fields with code tables, by group and field. */
const Coded = z.record(z.string(), z.record(z.string(), z.array(z.number().int())));

export const MacSettings = z.object({
  initial: MacConfigJson,
  value: MacConfigJson,
  min: MacConfigJson,
  max: MacConfigJson,
  coded: Coded,
});
export type MacSettings = z.infer<typeof MacSettings>;

export const AppSettings = z.object({
  initial: AppConfigJson,
  value: AppConfigJson,
  min: AppConfigJson,
  max: AppConfigJson,
});
export type AppSettings = z.infer<typeof AppSettings>;
/** The apps' settings the network hands out (onrp.settings.AppConfig). */
export type AppConfig = AppSettings['max'];
type AppField = keyof AppConfig & string;

/** One gateway's report (gw/settings). */
export const GatewaySettingsReport = z.object({
  confName: z.string(),
  hostConfName: z.string(),
  fixed: SettingsFixed.nullable(),
  mac: MacSettings.nullable(),
  app: AppSettings.nullable(),
  // The largest MacConfig the host's join server hands to a node (octets);
  // null: not reported.
  nodeMacConfigMax: z.number().int().nullable().default(null),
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
  mac: MacSettings.nullable(),
  app: AppSettings.nullable(),
  nodeMacConfigMax: z.number().int().nullable(),
  mismatch: z.array(z.string()),
});
export type NetworkSettingsView = z.infer<typeof NetworkSettingsView>;

/**
 * Where a setting is: a field of a MacConfig group, an airtime profile's
 * field (by numbers, onrp.cfg.Airtime), an app's.
 */
export type SettingRef =
  | { kind: 'mac'; group: string; field: string }
  | { kind: 'airtime'; profile: number; field: number }
  | { kind: 'app'; field: AppField };

/** One setting with the file's value, the running one, its range and codes. */
export interface Setting {
  ref: SettingRef;
  initial: number;
  value: number;
  min: number;
  max: number;
  allowed: number[];
}

export function sameRef(a: SettingRef, b: SettingRef): boolean {
  return JSON.stringify(a) === JSON.stringify(b);
}

function airtimeOf(c: MacConfig | undefined, profile: number, field: number): number | undefined {
  return c?.airtime?.find((a) => a.profile === profile && a.field === field)?.value ?? undefined;
}

/** Every setting the gateways report, in the protobuf's order. */
export function settingsOf(view: Pick<NetworkSettingsView, 'mac' | 'app'>): Setting[] {
  const out: Setting[] = [];
  const m = view.mac;
  for (const [group, fields] of Object.entries(m?.max ?? {})) {
    if (!m || group === 'version' || group === 'airtime' || fields == null) continue;
    for (const [field, max] of Object.entries(fields as Record<string, number>)) {
      const at = (c: MacConfig) => macField(c, group, field) ?? 0;
      out.push({
        ref: { kind: 'mac', group, field },
        initial: at(m.initial),
        value: at(m.value),
        min: at(m.min),
        max,
        allowed: m.coded[group]?.[field] ?? [],
      });
    }
  }
  for (const a of m?.max.airtime ?? []) {
    const p = a.profile ?? 0;
    const f = a.field ?? 0;
    out.push({
      ref: { kind: 'airtime', profile: p, field: f },
      initial: airtimeOf(m?.initial, p, f) ?? 0,
      value: airtimeOf(m?.value, p, f) ?? 0,
      min: airtimeOf(m?.min, p, f) ?? 0,
      max: a.value ?? 0,
      allowed: [],
    });
  }
  const app = view.app;
  for (const [field, max] of Object.entries(app?.max ?? {})) {
    if (!app || max == null) continue;
    const k = field as AppField;
    out.push({
      ref: { kind: 'app', field: k },
      initial: app.initial[k] ?? 0,
      value: app.value[k] ?? 0,
      min: app.min[k] ?? 0,
      max,
      allowed: [],
    });
  }
  return out;
}

/** The protobuf's name of a field, for people ("cluster_period_ms"). */
export function protoName(camel: string): string {
  return camel.replace(/[A-Z]/g, (c) => `_${c.toLowerCase()}`);
}

/** A setting's name for people, as the protobuf has it. */
export function settingName(ref: SettingRef): string {
  if (ref.kind === 'mac') return `${protoName(ref.group)}.${protoName(ref.field)}`;
  if (ref.kind === 'app') return protoName(ref.field);
  return `airtime profile ${ref.profile}, field ${ref.field}`;
}

/** Why a value does not fit a setting, or null. */
export function settingProblem(s: Setting, value: number): string | null {
  const name = settingName(s.ref);
  if (!Number.isInteger(value)) return `${name}: not a whole number`;
  if (s.allowed.length > 0 && !s.allowed.includes(value)) {
    return `${name}: one of ${s.allowed.join(', ')}`;
  }
  if (value < s.min || value > s.max) return `${name}: ${s.min}..${s.max}`;
  return null;
}

/** The channel and the report interval: set through fields of their own. */
export const CHANNEL_REF: SettingRef = { kind: 'mac', group: 'radio', field: 'channel' };
export const REPORT_INTERVAL_REF: SettingRef = { kind: 'app', field: 'reportIntervalS' };
export const DIAG_INTERVAL_REF: SettingRef = { kind: 'app', field: 'diagIntervalS' };

/** The setting at ref in the gateways' report, if they have it. */
export function settingAt(
  view: Pick<NetworkSettingsView, 'mac' | 'app'>,
  ref: SettingRef,
): Setting | undefined {
  return settingsOf(view).find((s) => sameRef(s.ref, ref));
}

/** The random access door's period with routers: a multiple of this many frames. */
export const DOOR_GRID_FRAMES = 5;

/**
 * Two settings that do not go together (the stack's check of a whole
 * configuration, onrp_mac_cfg_validate()): where nodes route, the random
 * access door comes every 5, 10, 15 ... frames. A router's own door needs
 * frames in which neither its slot nor its parent's beacon ever comes, and
 * other periods leave none. The gateways refuse such a configuration and
 * run on their settings file's values; said here, before it is sent.
 *
 * Looked at as the gateways get the pair: what the cloud sends (`stored`,
 * the operator's settings so far, with the change) on top of their
 * settings file's values. Not the value they run: that one is old while a
 * gateway is offline, and the file's while they refuse what is stored.
 * Only when the change sets one of the two: a pair stored wrong holds up
 * no other change, and one change that makes it right is taken.
 */
function doorProblem(
  view: NetworkSettingsView,
  change: NetworkConfigChange,
  stored: MacConfig,
): string | null {
  const refs = [
    { group: 'mesh', field: 'routersPerParent' },
    { group: 'rach', field: 'everyFrames' },
  ];
  const sent = macApply(stored, change.mac, undefined);
  const [routers, every] = refs.map(
    ({ group, field }) => macField(sent, group, field) ?? macField(view.mac?.initial, group, field),
  );
  const touched = refs.some(({ group, field }) => change.mac?.[group]?.[field] !== undefined);
  if (!touched || routers === undefined || every === undefined) return null;
  if (routers === 0 || every % DOOR_GRID_FRAMES === 0) return null;
  return `rach.every_frames: a multiple of ${DOOR_GRID_FRAMES} while mesh.routers_per_parent is above 0`;
}

/**
 * What in a change does not fit the network's settings: a field its
 * gateways do not have, a value out of its safe range or codes, two
 * values that do not go together. Empty: it fits. Null values (back to
 * the file's) always fit their own range. `stored`: the MAC configuration
 * the operator set so far (the network's `mac`), which the change goes
 * onto.
 */
export function changeProblems(
  view: NetworkSettingsView,
  change: NetworkConfigChange,
  stored: MacConfig,
): string[] {
  const all = settingsOf(view);
  const out: string[] = [];
  const one = (ref: SettingRef, value: number | null | undefined) => {
    if (value == null) return;
    const s = all.find((x) => sameRef(x.ref, ref));
    if (!s) out.push(`${settingName(ref)}: not a setting of the network's gateways`);
    else {
      const p = settingProblem(s, value);
      if (p) out.push(p);
    }
  };
  for (const [group, fields] of Object.entries(change.mac ?? {})) {
    for (const [field, value] of Object.entries(fields)) {
      const ref: SettingRef = { kind: 'mac', group, field };
      if (sameRef(ref, CHANNEL_REF)) out.push(`${settingName(ref)}: set the network's channel`);
      else one(ref, value);
    }
  }
  for (const a of change.airtime ?? []) {
    one({ kind: 'airtime', profile: a.profile, field: a.field }, a.value);
  }
  one(CHANNEL_REF, change.channel);
  one(REPORT_INTERVAL_REF, change.reportIntervalS);
  const door = doorProblem(view, change, stored);
  if (door) out.push(door);
  return out;
}

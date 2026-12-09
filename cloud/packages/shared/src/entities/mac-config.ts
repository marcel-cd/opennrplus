// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { onrp } from '../proto/generated/uplinks.js';

/**
 * The MAC configuration (rule C2, plan 4.5d-3a; proto/mac-config_001.proto):
 * onrp.cfg.MacConfig as protobufjs has it — a group per message, every
 * field named and numbered by the protobuf (proto3 JSON names), absent:
 * the firmware's. The same message the gateways get (NetworkConfig) and
 * report (gw/settings); never names on a link.
 */
export type MacConfig = onrp.cfg.IMacConfig;

const FieldName = z.string().regex(/^[a-z][A-Za-z0-9]*$/);
const Int = z.number().int().min(-0x80000000).max(0xffffffff);

/** onrp.cfg.AirtimeField: the fields of a profile the configuration sets. */
export const AIRTIME_REPETITION = 1;
export const AIRTIME_LISTEN_EVERY = 2;
export const AIRTIME_ALWAYS_LISTEN = 3;

/** One airtime setting (onrp.cfg.Airtime): a profile's field, by numbers. */
export const AirtimeSetting = z.object({
  profile: z.number().int().min(0).max(255),
  field: z.number().int().min(AIRTIME_REPETITION).max(AIRTIME_ALWAYS_LISTEN),
  value: Int,
});

const Shape = z
  .object({
    version: Int.optional(),
    airtime: z.array(AirtimeSetting).optional(),
  })
  .catchall(z.record(FieldName, Int));

/** A MacConfig as JSON (the store, a report): groups of fields, the airtime list. */
export const MacConfigJson = z.custom<MacConfig>((v) => Shape.safeParse(v).success, {
  message: 'not an onrp.cfg.MacConfig',
});

/** A field of a group, if c has it. */
export function macField(
  c: MacConfig | undefined,
  group: string,
  field: string,
): number | undefined {
  const g = (c as Record<string, unknown> | undefined)?.[group];
  if (g == null || typeof g !== 'object' || Array.isArray(g)) return undefined;
  const v = (g as Record<string, unknown>)[field];
  return typeof v === 'number' ? v : undefined;
}

/** The groups of c with their fields (not the version, not the airtime). */
export function macGroups(c: MacConfig | undefined): [string, Record<string, number>][] {
  return Object.entries(c ?? {}).filter(
    (e): e is [string, Record<string, number>] =>
      e[0] !== 'version' && e[0] !== 'airtime' && e[1] != null && typeof e[1] === 'object',
  );
}

/** An airtime setting to change: null back to the firmware's. */
export interface AirtimeChange {
  profile: number;
  field: number;
  value: number | null;
}

/**
 * c with a change: a field to a value, null removes it (back to the
 * settings file's); a group without fields goes. c is not changed.
 */
export function macApply(
  c: MacConfig,
  mac: Record<string, Record<string, number | null>> | undefined,
  airtime: AirtimeChange[] | undefined,
): MacConfig {
  const out: Record<string, unknown> = {};
  for (const [g, fields] of macGroups(c)) out[g] = { ...fields };
  for (const [g, fields] of Object.entries(mac ?? {})) {
    const grp = (out[g] ?? {}) as Record<string, number>;
    for (const [f, v] of Object.entries(fields)) {
      if (v == null) delete grp[f];
      else grp[f] = v;
    }
    if (Object.keys(grp).length > 0) out[g] = grp;
    else delete out[g];
  }
  const list = (c.airtime ?? []).filter(
    (a) => !(airtime ?? []).some((x) => x.profile === a.profile && x.field === a.field),
  );
  for (const a of airtime ?? []) {
    if (a.value != null) list.push({ profile: a.profile, field: a.field, value: a.value });
  }
  if (list.length > 0) out.airtime = list;
  return out as MacConfig;
}

/**
 * Only what the gateways know (their report's highest values, plan 4.10b):
 * a field another firmware generation dropped is not sent. Null: no
 * report yet, all of c.
 */
export function macKnown(c: MacConfig, max: MacConfig | null): MacConfig {
  if (!max) return c;
  const out: Record<string, unknown> = {};
  for (const [g, fields] of macGroups(c)) {
    const kept = Object.fromEntries(
      Object.entries(fields).filter(([f]) => macField(max, g, f) !== undefined),
    );
    if (Object.keys(kept).length > 0) out[g] = kept;
  }
  const air = (c.airtime ?? []).filter((a) =>
    (max.airtime ?? []).some((m) => m.profile === a.profile && m.field === a.field),
  );
  if (air.length > 0) out.airtime = air;
  return out as MacConfig;
}

/** Its size on the wire with a version (what a node's update carries). */
export function macEncodedSize(c: MacConfig, version: number): number {
  return onrp.cfg.MacConfig.encode(onrp.cfg.MacConfig.fromObject({ ...c, version })).finish()
    .length;
}

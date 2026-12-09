// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { AirtimeSetting, MacConfigJson } from './mac-config.js';

/**
 * The network configuration (rule C2, doc/stack/mac.org "Configuration"):
 * which settings exist, the settings file's values and the safe ranges
 * come from the gateways' reports (plan 4.10b, entities/settings.ts: the
 * cloud keeps no copy). Not set through `mac`: radio.channel (the
 * network's own `channel`) and the version; nor what a running network
 * cannot change (MCS, door, security mode, a profile's part length: fixed
 * in the settings file, plan 4.10).
 */
/**
 * Airtime profiles (plan 4.7; doc/architecture.org "Airtime rules"): code
 * in the gateway's radio firmware — the network app — and the stack's
 * `default`; the gateway reports them in its gw/status. The configuration
 * sets the fields a profile names tunable by the profile's id and the field's
 * number (onrp.cfg.Airtime, plan 4.5d-3a); the radio skips a profile it
 * does not have. Name and label are for people.
 */
export const AIRTIME_FIELDS = [
  // The `tunable` bits of a profile (<onrp/mac/airtime.h>) and the field's
  // number in onrp.cfg.AirtimeField; the ranges come with the gateways'
  // settings (plan 4.10b). The length is never tunable since plan 4.10: it
  // is code (0: the network's).
  { field: 'repetition', bit: 1, id: 1 },
  { field: 'length', bit: 2, id: null },
  { field: 'listen_every', bit: 4, id: 2 },
  { field: 'always_listen', bit: 8, id: 3 },
] as const;
export type AirtimeField = (typeof AIRTIME_FIELDS)[number]['field'];

/** One profile as a gateway reports it (AirtimeProfile, cloud-uplink_001.proto). */
export const AirtimeProfileReport = z.object({
  // Its number in the configuration (onrp.cfg.Airtime.profile); 0 the default.
  id: z.number().int().min(0).max(255),
  name: z.string().regex(/^[a-z0-9_]{1,15}$/),
  label: z.string().max(31),
  // AIRTIME_FIELDS bits.
  tunable: z.number().int().min(0).max(15),
  // Its values in the firmware: what an unset key means.
  repetition: z.number().int().min(0).max(255),
  length: z.number().int().min(0).max(15),
  listenEvery: z.number().int().min(0).max(255),
  alwaysListen: z.boolean(),
});
export type AirtimeProfileReport = z.infer<typeof AirtimeProfileReport>;

/** A profile of the network's gateways, with the codes of those reporting it. */
export const AirtimeProfileView = AirtimeProfileReport.extend({
  gateways: z.array(z.string()),
});
export type AirtimeProfileView = z.infer<typeof AirtimeProfileView>;

/** A profile's value of a field in the firmware. */
export function airtimeValue(p: AirtimeProfileReport, f: AirtimeField): number {
  if (f === 'repetition') return p.repetition;
  if (f === 'length') return p.length;
  if (f === 'listen_every') return p.listenEvery;
  return p.alwaysListen ? 1 : 0;
}

/**
 * What the operator changes: a field to a value, or `null` back to the
 * settings file's. Which exist and their safe ranges: the gateways'
 * settings (plan 4.10b); the backend checks against them.
 */
export const NetworkConfigChange = z
  .object({
    // The operating channel (0 = the radio scans); null: the file's.
    channel: z.number().int().min(0).max(0xffff).nullable().optional(),
    // How often the nodes report (C1, plan 5.3); to them with their next
    // join; null: the file's.
    reportIntervalS: z.number().int().nullable().optional(),
    // Partial: MacConfig fields by group (proto3 JSON names, e.g.
    // { beacon: { clusterPeriodMs: 500 } }).
    mac: z
      .record(
        z.string().regex(/^[a-z][A-Za-z0-9]*$/),
        z.record(
          z.string().regex(/^[a-z][A-Za-z0-9]*$/),
          z.number().int().min(-0x80000000).max(0x7fffffff).nullable(),
        ),
      )
      .optional(),
    // Airtime profiles' fields (plan 4.7) by the profile's id and the field.
    airtime: z
      .array(AirtimeSetting.extend({ value: AirtimeSetting.shape.value.nullable() }))
      .optional(),
  })
  .strict();
export type NetworkConfigChange = z.infer<typeof NetworkConfigChange>;

/** The network's configuration as the cloud holds it (no keys). */
export const NetworkConfigView = z.object({
  networkId: z.number().int(),
  version: z.number().int(),
  // null: the settings file's (plan 4.10b).
  channel: z.number().int().nullable(),
  // The MAC configuration the operator set (onrp.cfg.MacConfig).
  mac: MacConfigJson,
  reportIntervalS: z.number().int().nullable(),
  // The network's join key as the nodes show it (`join`): SHA-256(x || y),
  // 16 octets in hex; null until a gateway needed it (plan 3.4c).
  joinKeyFingerprint: z.string().nullable(),
  // The MAC keys' Key Index (TS 103 636-4 6.4.3.1) and a running rekey
  // (K2, plan 5.5): handing the next pair out, or the grace after the
  // switch; when that phase ends, and why the rekey started.
  keyIndex: z.number().int().min(0).max(3),
  rekey: z
    .object({
      phase: z.enum(['handing_out', 'grace']),
      endsAt: z.coerce.date(),
      reason: z.string(),
    })
    .nullable(),
});
export type NetworkConfigView = z.infer<typeof NetworkConfigView>;

const Key128Hex = z.string().regex(/^[0-9a-fA-F]{32}$/, '32 hex digits');

/**
 * Replace the network's ID and keys — e.g. to take over the values a bench
 * network already runs on. Every node keyed with the old ones loses the
 * network until it gets the new ones.
 */
export const NetworkParamsImport = z
  .object({
    networkId: z
      .number()
      .int()
      .min(0x100)
      .max(0xffffffff)
      .refine((n) => (n & 0xff) !== 0, { message: 'Network ID: 8 LSB must not be 0' }),
    macIntegrityKey: Key128Hex,
    macCipherKey: Key128Hex,
  })
  .strict();
export type NetworkParamsImport = z.infer<typeof NetworkParamsImport>;

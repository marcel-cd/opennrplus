// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

/**
 * The network configuration's keys (rule C2, doc/stack/mac.org
 * "Configuration"): which exist, the settings file's value and the safe
 * range come from the gateways' reports (plan 4.10b, entities/settings.ts:
 * the cloud keeps no copy). Not set this way: `radio.channel` (the
 * network's own `channel`) and `version`; nor what a running network
 * cannot change (MCS, door, security mode, a policy's part length: fixed
 * in the settings file, plan 4.10).
 */
export const MAC_KEY_RE = /^[a-z][a-z0-9_]*(\.[a-z0-9_]+){1,2}$/;

/**
 * Airtime policies (plan 4.7; doc/architecture.org "Airtime rules"): code
 * in the gateway's radio firmware — the network app — and the stack's
 * `default`; the gateway reports them in its gw/status. The fields a
 * policy names tunable are configuration keys `airtime.<policy>.<field>`;
 * the cloud takes any such key, the radio skips one of a policy it does
 * not have.
 */
export const AIRTIME_FIELDS = [
  // The `tunable` bits of a policy (<onrp/mac/airtime.h>); the ranges come
  // with the gateways' settings (plan 4.10b). The length is never tunable
  // since plan 4.10: it is code (0: the network's).
  { field: 'repetition', bit: 1 },
  { field: 'length', bit: 2 },
  { field: 'listen_every', bit: 4 },
  { field: 'always_listen', bit: 8 },
] as const;
export type AirtimeField = (typeof AIRTIME_FIELDS)[number]['field'];

/** One policy as a gateway reports it (AirtimePolicy, cloud-uplink_001.proto). */
export const AirtimePolicyReport = z.object({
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
export type AirtimePolicyReport = z.infer<typeof AirtimePolicyReport>;

/** A policy of the network's gateways, with the codes of those reporting it. */
export const AirtimePolicyView = AirtimePolicyReport.extend({
  gateways: z.array(z.string()),
});
export type AirtimePolicyView = z.infer<typeof AirtimePolicyView>;

/** A policy's value of a field in the firmware. */
export function airtimeValue(p: AirtimePolicyReport, f: AirtimeField): number {
  if (f === 'repetition') return p.repetition;
  if (f === 'length') return p.length;
  if (f === 'listen_every') return p.listenEvery;
  return p.alwaysListen ? 1 : 0;
}

/**
 * What the operator changes: a key to a value, or `null` back to the
 * settings file's. Which keys exist and their safe ranges: the gateways'
 * settings (plan 4.10b); the backend checks against them.
 */
export const NetworkConfigChange = z
  .object({
    // The operating channel (0 = the radio scans); null: the file's.
    channel: z.number().int().min(0).max(0xffff).nullable().optional(),
    // How often the nodes report (C1, plan 5.3); to them with their next
    // join; null: the file's.
    reportIntervalS: z.number().int().nullable().optional(),
    // Partial: a MAC key or an airtime policy's field (plan 4.7).
    mac: z
      .record(
        z.string().regex(MAC_KEY_RE, 'not a configuration key name'),
        z.number().int().min(-0x80000000).max(0x7fffffff).nullable(),
      )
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
  mac: z.record(z.string(), z.number().int()),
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

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

/**
 * The MAC configuration keys the cloud may set for a network (rule C2;
 * names and defaults in doc/stack/mac.md, "Configuration"; the firmware's
 * list is firmware/stack/src/mac/config/cfg_keys.c). Not here:
 * `radio.channel` (the network's own `channel`) and `version`; nor what a
 * running network cannot change — the MCS, the random access door, the
 * security mode and a policy's part length are fixed in the firmware's
 * settings file (plan 4.10, firmware/conf/). The radio checks the safe
 * ranges; a configuration it refuses leaves the one it runs.
 */
export const MAC_CONFIG_KEYS = [
  'beacon.cluster_period_ms',
  'beacon.network_period_ms',
  'beacon.count_to_trigger',
  'beacon.rel_quality_db',
  'beacon.min_quality_db',
  'rach.every_frames',
  'rach.cw_min_sig',
  'rach.cw_max_sig',
  'assoc.max_children',
  'assoc.reject_time_s',
  'join.max_pledges',
  'join.pledge_time_s',
  'join.window_s',
  'join.session_s',
  'join.retry_after_s',
  'join.reply_s',
  'join.attempts',
  'join.search_s',
  'rekey.retry_s',
  'rekey.switch_s',
  'rekey.grace_s',
  'keepalive.ul_period_s',
  'keepalive.forget_after',
  'radio.tx_power_dbm',
  'harq.max_retx',
  't2.guard_us',
  't2.fallback_after',
  'loss.max_missed',
] as const;
export const MacConfigKey = z.enum(MAC_CONFIG_KEYS);
export type MacConfigKey = z.infer<typeof MacConfigKey>;

/**
 * Airtime policies (plan 4.7; doc/architecture.md "Airtime rules"): code
 * in the gateway's radio firmware — the network app — and the stack's
 * `default`; the gateway reports them in its gw/status. The fields a
 * policy names tunable are configuration keys `airtime.<policy>.<field>`;
 * the cloud takes any such key, the radio skips one of a policy it does
 * not have.
 */
export const AIRTIME_FIELDS = [
  // The stack's ranges (firmware/stack/src/mac/config/cfg_airtime.c).
  { field: 'repetition', bit: 1, min: 0, max: 255 },
  // Never tunable since plan 4.10: the length is code (0: the network's).
  { field: 'length', bit: 2, min: 2, max: 8 },
  { field: 'listen_every', bit: 4, min: 1, max: 255 },
  { field: 'always_listen', bit: 8, min: 0, max: 1 },
] as const;
export type AirtimeField = (typeof AIRTIME_FIELDS)[number]['field'];

// The length is code only (plan 4.10): no key.
export const AIRTIME_KEY_RE = /^airtime\.[a-z0-9_]{1,15}\.(repetition|listen_every|always_listen)$/;

export function isAirtimeKey(k: string): boolean {
  return AIRTIME_KEY_RE.test(k);
}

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
 * The firmware's default of each key (firmware/stack/src/mac/config/
 * cfg_defaults.c; doc/stack/mac.md): what a key left unset means. Kept in
 * step with the firmware by hand.
 */
export const MAC_CONFIG_DEFAULTS: Record<MacConfigKey, number> = {
  'beacon.cluster_period_ms': 2000,
  'beacon.network_period_ms': 4000,
  'beacon.count_to_trigger': 4,
  'beacon.rel_quality_db': 3,
  'beacon.min_quality_db': 3,
  'rach.every_frames': 10,
  'rach.cw_min_sig': 1,
  'rach.cw_max_sig': 1,
  'assoc.max_children': 32,
  'assoc.reject_time_s': 60,
  'join.max_pledges': 2,
  'join.pledge_time_s': 120,
  'join.window_s': 120,
  'join.session_s': 180,
  'join.retry_after_s': 30,
  'join.reply_s': 60,
  'join.attempts': 3,
  'join.search_s': 180,
  'rekey.retry_s': 30,
  'rekey.switch_s': 300,
  'rekey.grace_s': 600,
  'keepalive.ul_period_s': 10,
  'keepalive.forget_after': 3,
  'radio.tx_power_dbm': 10,
  'harq.max_retx': 3,
  't2.guard_us': 50,
  't2.fallback_after': 3,
  'loss.max_missed': 3,
};

/** What the operator changes: a key to a value, or `null` back to the default. */
export const NetworkConfigChange = z
  .object({
    channel: z.number().int().min(0).max(0xffff).optional(),
    // How often the nodes report (C1, plan 5.3); to them with their next join.
    reportIntervalS: z.number().int().min(10).max(86_400).optional(),
    // Partial: z.record with an enum key wants every key (zod 4).
    // The MAC keys above, or an airtime policy's (plan 4.7).
    mac: z
      .record(
        z.string().refine((k) => MacConfigKey.safeParse(k).success || isAirtimeKey(k), {
          message: 'not a MAC configuration key',
        }),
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
  channel: z.number().int(),
  mac: z.record(z.string(), z.number().int()),
  reportIntervalS: z.number().int(),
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

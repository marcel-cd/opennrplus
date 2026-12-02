// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

/**
 * The MAC configuration keys the cloud may set for a network (rule C2;
 * names and defaults in doc/stack/mac.md, "Configuration"; the firmware's
 * list is firmware/stack/src/mac/config/cfg_keys.c). Not here:
 * `radio.channel` (the network's own `channel`), `security.mode` (the
 * network's security is not a tuning knob) and `version`. The radio checks
 * the ranges; a configuration it refuses leaves the one it runs.
 */
export const MAC_CONFIG_KEYS = [
  'beacon.cluster_period_ms',
  'beacon.network_period_ms',
  'beacon.count_to_trigger',
  'beacon.rel_quality_db',
  'beacon.min_quality_db',
  'rach.every_frames',
  'rach.length_slots',
  'rach.cw_min_sig',
  'rach.cw_max_sig',
  'alloc.repeat_frames.battery',
  'alloc.listen_every.battery',
  'alloc.repeat_frames.mains',
  'alloc.repeat_frames.router_parent',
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
  'radio.mcs',
  'harq.max_retx',
  't2.guard_us',
  't2.fallback_after',
  'loss.max_missed',
] as const;
export const MacConfigKey = z.enum(MAC_CONFIG_KEYS);
export type MacConfigKey = z.infer<typeof MacConfigKey>;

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
  'rach.length_slots': 2,
  'rach.cw_min_sig': 1,
  'rach.cw_max_sig': 1,
  'alloc.repeat_frames.battery': 250,
  'alloc.listen_every.battery': 4,
  'alloc.repeat_frames.mains': 100,
  'alloc.repeat_frames.router_parent': 10,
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
  'radio.mcs': 2,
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
    mac: z
      .partialRecord(MacConfigKey, z.number().int().min(-0x80000000).max(0x7fffffff).nullable())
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

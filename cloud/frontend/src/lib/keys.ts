// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * The runtime keys in plain words (doc/stack/mac.org, Configuration; plan
 * 6.3e). Which keys exist, their values and safe ranges come from the
 * gateways (plan 4.10b); a key not listed here shows by its name.
 */
export interface KeyText {
  label: string;
  unit?: string;
  help: string;
}

export const GROUPS: { title: string; prefix: string[] }[] = [
  { title: 'Radio', prefix: ['radio.'] },
  { title: 'Beacons', prefix: ['beacon.'] },
  { title: 'Random access', prefix: ['rach.'] },
  { title: 'Nodes', prefix: ['report_interval_s', 'keepalive.', 'assoc.', 'loss.'] },
  { title: 'Airtime policies', prefix: ['airtime.'] },
  { title: 'Joining', prefix: ['join.'] },
  { title: 'Network keys', prefix: ['rekey.'] },
  { title: 'Radio timing', prefix: ['harq.', 't2.'] },
];

const T: Record<string, KeyText> = {
  'radio.channel': {
    label: 'Channel',
    help: '0: the gateway picks the quietest channel of band 1 at its start.',
  },
  'radio.tx_power_dbm': {
    label: 'Transmit power',
    unit: 'dBm',
    help: 'Higher reaches further and uses more battery.',
  },
  'beacon.cluster_period_ms': {
    label: 'Cluster beacon every',
    unit: 'ms',
    help: 'Shorter: nodes find the gateway faster and keep in time; longer: less air.',
  },
  'beacon.network_period_ms': {
    label: 'Network beacon every',
    unit: 'ms',
    help: 'The beacon a searching node finds first.',
  },
  'beacon.count_to_trigger': {
    label: 'Count to trigger',
    help: 'Beacons a node counts before it moves to a better FT (mobility; not used by our nodes yet).',
  },
  'beacon.rel_quality_db': {
    label: 'Relative quality',
    unit: 'dB',
    help: 'How much better another FT must be before a node moves to it.',
  },
  'beacon.min_quality_db': {
    label: 'Minimum quality',
    unit: 'dB',
    help: "A node takes an FT only this far above the radio's sensitivity (TS 103 636-4 5.1.4).",
  },
  'rach.every_frames': {
    label: 'Random access window every',
    unit: 'frames',
    help: 'How often new nodes, and nodes without a slot, may send. 10 frames: 100 ms.',
  },
  'rach.cw_min_sig': {
    label: 'Contention window, smallest',
    unit: '× 8 subslots',
    help: 'Random access waits a random number of subslots below this before it sends.',
  },
  'rach.cw_max_sig': {
    label: 'Contention window, largest',
    unit: '× 256 subslots',
    help: 'The window grows up to this after a collision.',
  },
  report_interval_s: {
    label: 'Send readings every',
    unit: 's',
    help: 'Nodes take a new value when they join again.',
  },
  'keepalive.ul_period_s': {
    label: 'Keep-alive every',
    unit: 's',
    help: 'A silent node says it is still there this often.',
  },
  'keepalive.forget_after': {
    label: 'Forget a node after',
    unit: 'keep-alives',
    help: 'The gateway drops a node it has not heard for this many keep-alive periods.',
  },
  'assoc.max_children': {
    label: 'Nodes per gateway',
    help: 'More are refused ("no sufficient capacity").',
  },
  'assoc.reject_time_s': {
    label: 'Wait after a refusal',
    unit: 's',
    help: 'How long a refused node waits before it asks again.',
  },
  'loss.max_missed': {
    label: 'Link lost after',
    unit: 'missed',
    help: 'Beacons or answers missed in a row before a node searches again.',
  },
  'harq.max_retx': {
    label: 'HARQ retries',
    help: 'Times a radio block is sent again before it is given up (TS 103 636-4 5.5).',
  },
  't2.guard_us': {
    label: 'Window guard',
    unit: 'µs',
    help: 'The margin around each receive window on a slot.',
  },
  't2.fallback_after': {
    label: 'Follow the beacons after',
    unit: 'slots',
    help: 'Slots without a time correction before a node follows the beacons again.',
  },
  'join.max_pledges': {
    label: 'New nodes at the same time',
    help: 'Nodes a gateway takes on a plain link while they join.',
  },
  'join.pledge_time_s': {
    label: 'Time to join',
    unit: 's',
    help: 'After this the gateway lets go of a joining node.',
  },
  'join.window_s': {
    label: 'Joining stays open for',
    unit: 's',
    help: "After the gateway's button, for one node.",
  },
  'join.session_s': {
    label: 'Join session kept',
    unit: 's',
    help: 'An unused join session is freed after this.',
  },
  'join.retry_after_s': {
    label: 'Ask again after',
    unit: 's',
    help: 'A node waiting for approval asks again this often.',
  },
  'join.reply_s': {
    label: 'Wait for an answer',
    unit: 's',
    help: 'A joining node starts over without an answer this long.',
  },
  'join.attempts': {
    label: 'Tries per network',
    help: 'A joining node gives up on a network after this many tries.',
  },
  'join.search_s': {
    label: 'Search for a network',
    unit: 's',
    help: 'A join that has not found a network after this ends.',
  },
  'rekey.retry_s': {
    label: 'Hand the keys again after',
    unit: 's',
    help: 'A node that did not answer gets the next keys again after this.',
  },
  'rekey.switch_s': {
    label: 'Switch to new keys after',
    unit: 's',
    help: 'How long the next keys are handed out before the gateways use them.',
  },
  'rekey.grace_s': { label: 'Old keys still accepted for', unit: 's', help: 'After the switch.' },
};

const POLICY_FIELD: Record<string, KeyText> = {
  repetition: {
    label: 'own slot every',
    unit: 'frames',
    help: 'How often a node of this policy may send; 250 frames: 2.5 s. A node takes a change when it connects again.',
  },
  listen_every: {
    label: 'listens every',
    unit: 'slots',
    help: 'How often a node of this policy listens for messages from the cloud.',
  },
  always_listen: {
    label: 'always listening',
    unit: '0 / 1',
    help: '1: the node listens all the time and sends by random access.',
  },
};

export function keyText(name: string, policyLabel?: (p: string) => string): KeyText {
  const t = T[name];
  if (t) return t;
  const m = /^airtime\.([a-z0-9_]+)\.([a-z_]+)$/.exec(name);
  const f = m?.[2] ? POLICY_FIELD[m[2]] : undefined;
  if (m?.[1] && f) {
    const p = policyLabel?.(m[1]) ?? m[1];
    return { ...f, label: `${p}: ${f.label}` };
  }
  return { label: name, help: '' };
}

export function groupOf(name: string): string {
  return (
    GROUPS.find((g) => g.prefix.some((p) => name === p || name.startsWith(p)))?.title ?? 'Other'
  );
}

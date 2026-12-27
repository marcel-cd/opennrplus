// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  AIRTIME_ALWAYS_LISTEN,
  AIRTIME_LISTEN_EVERY,
  AIRTIME_REPETITION,
  type AppConfig,
  type MacConfig,
  type SettingRef,
  settingName,
} from '@opennrplus/shared';
import { MESH_TEXTS } from './keys-mesh.js';

/**
 * The settings in plain words (doc/stack/mac.org, Configuration),
 * by their place in the protobuf (onrp.cfg.MacConfig, AppConfig):
 * a misspelt field does not compile. Which settings exist, their values
 * and safe ranges come from the gateways; one not listed here
 * shows by its protobuf name.
 */
export interface KeyText {
  label: string;
  unit?: string;
  help: string;
}

type Group = Exclude<keyof MacConfig, 'version' | 'airtime' | '$unknowns'>;
type Texts = { [G in Group]?: { [F in keyof NonNullable<MacConfig[G]>]?: KeyText } };

/** The cards of the settings tab: MAC groups, the app's, the airtime. */
export const GROUPS: { title: string; mac: string[]; app?: string[]; airtime?: true }[] = [
  { title: 'Radio', mac: ['radio'] },
  { title: 'Beacons', mac: ['beacon'] },
  { title: 'Random access', mac: ['rach'] },
  { title: 'Nodes', mac: ['keepalive', 'assoc', 'loss'], app: ['reportIntervalS'] },
  { title: 'Mesh', mac: ['mesh'] },
  { title: 'Airtime profiles', mac: [], airtime: true },
  { title: 'Joining', mac: ['join'] },
  { title: 'Network keys', mac: ['rekey'] },
  { title: 'Radio timing', mac: ['harq', 't2'] },
];

const T: Texts = {
  radio: {
    channel: {
      label: 'Channel',
      help: '0: the gateway picks the quietest channel of band 1 at its start.',
    },
    txPowerDbm: {
      label: 'Transmit power',
      unit: 'dBm',
      help: 'Higher reaches further and uses more battery.',
    },
  },
  beacon: {
    clusterPeriodMs: {
      label: 'Cluster beacon every',
      unit: 'ms',
      help: 'Shorter: nodes find the gateway faster and keep in time; longer: less air. 50 ms at least: a cell needs frames without a beacon.',
    },
    networkPeriodMs: {
      label: 'Network beacon every',
      unit: 'ms',
      help: 'The beacon a searching node finds first. 100 ms at least.',
    },
    networkChannel: {
      label: 'Beacon channel',
      help: 'Every parent sends its network beacon on this channel too, and a searching node listens there first. 0: none, a node goes through every channel.',
    },
    countToTrigger: {
      label: 'Count to trigger',
      help: 'Beacons a node counts before it moves to a better FT (mobility; not used by our nodes yet).',
    },
    relQualityDb: {
      label: 'Relative quality',
      unit: 'dB',
      help: 'How much better another FT must be before a node moves to it.',
    },
    minQualityDb: {
      label: 'Minimum quality',
      unit: 'dB',
      help: "A node takes an FT only this far above the radio's sensitivity (TS 103 636-4 5.1.4).",
    },
  },
  rach: {
    everyFrames: {
      label: 'Random access window every',
      unit: 'frames',
      help: 'How often new nodes, and nodes without a slot, may send. 10 frames: 100 ms. 3 frames at least; with routers (routers per parent above 0) a multiple of 5.',
    },
    cwMinSig: {
      label: 'Contention window, smallest',
      unit: '× 8 subslots',
      help: 'Random access waits a random number of subslots below this before it sends.',
    },
    cwMaxSig: {
      label: 'Contention window, largest',
      unit: '× 256 subslots',
      help: 'The window grows up to this after a collision.',
    },
  },
  keepalive: {
    ulPeriodS: {
      label: 'Keep-alive every',
      unit: 's',
      help: 'A silent node says it is still there this often.',
    },
    forgetAfter: {
      label: 'Forget a node after',
      unit: 'keep-alives',
      help: 'The gateway drops a node it has not heard for this many keep-alive periods.',
    },
  },
  assoc: {
    maxChildren: {
      label: 'Nodes per parent',
      help: 'How many nodes the gateway and each router take. More are refused and go to a router; lowered below what a parent has, it sends the weakest away at once.',
    },
    rejectTimeS: {
      label: 'Wait after a refusal',
      unit: 's',
      help: 'How long a refused node waits before it asks again.',
    },
  },
  loss: {
    maxMissed: {
      label: 'Link lost after',
      unit: 'missed',
      help: 'Beacons or answers missed in a row before a node searches again. Answers count only when none came for as many beacon periods: a parent that still answers now and then is kept.',
    },
    unansweredAfter: {
      label: 'Link lost without an answer for',
      unit: 'keep-alives',
      help: 'A node whose messages its parent has not answered for this many keep-alive periods searches again — also when it could not send at all.',
    },
  },
  mesh: MESH_TEXTS,
  harq: {
    maxRetx: {
      label: 'HARQ retries',
      help: 'Times a radio block is sent again before it is given up (TS 103 636-4 5.5).',
    },
  },
  t2: {
    guardUs: {
      label: 'Window guard',
      unit: 'µs',
      help: 'The margin around each receive window on a slot.',
    },
    fallbackAfter: {
      label: 'Follow the beacons after',
      unit: 'slots',
      help: 'Slots without a time correction before a node follows the beacons again.',
    },
  },
  join: {
    maxPledges: {
      label: 'New nodes at the same time',
      help: 'Nodes a gateway takes on a plain link while they join.',
    },
    pledgeTimeS: {
      label: 'Time to join',
      unit: 's',
      help: 'After this the gateway lets go of a joining node.',
    },
    windowS: {
      label: 'Joining stays open for',
      unit: 's',
      help: "After the gateway's button, for one node.",
    },
    sessionS: {
      label: 'Join session kept',
      unit: 's',
      help: 'An unused join session is freed after this.',
    },
    retryAfterS: {
      label: 'Ask again after',
      unit: 's',
      help: 'A node waiting for approval asks again this often.',
    },
    replyS: {
      label: 'Wait for an answer',
      unit: 's',
      help: 'A joining node starts over without an answer this long.',
    },
    attempts: {
      label: 'Tries per network',
      help: 'A joining node gives up on a network after this many tries.',
    },
    searchS: {
      label: 'Search for a network',
      unit: 's',
      help: 'A join that has not found a network after this ends.',
    },
  },
  rekey: {
    retryS: {
      label: 'Hand the keys again after',
      unit: 's',
      help: 'A node that did not answer gets the next keys again after this.',
    },
    switchS: {
      label: 'Switch to new keys after',
      unit: 's',
      help: 'How long the next keys are handed out before the gateways use them.',
    },
    graceS: { label: 'Old keys still accepted for', unit: 's', help: 'After the switch.' },
  },
};

const APP: { [F in keyof AppConfig & string]?: KeyText } = {
  reportIntervalS: {
    label: 'Nodes report every',
    unit: 's',
    help: 'How often a node sends its status; to each node with its next join.',
  },
};

const PROFILE_FIELD: Record<number, KeyText> = {
  [AIRTIME_REPETITION]: {
    label: 'own slot every',
    unit: 'frames',
    help: 'How often a node of this profile may send; 250 frames: 2.5 s. A node takes a change when it connects again. With routers take a multiple of 5: with other values a router may find no place for its cell, or a node none for its slot.',
  },
  [AIRTIME_LISTEN_EVERY]: {
    label: 'listens every',
    unit: 'slots',
    help: 'How often a node of this profile listens for messages from the cloud.',
  },
  [AIRTIME_ALWAYS_LISTEN]: {
    label: 'always listening',
    unit: '0 / 1',
    help: '1: the node listens all the time and sends by random access.',
  },
};

/** A setting in plain words; an airtime profile by its label. */
export function keyText(ref: SettingRef, profileLabel?: (id: number) => string): KeyText {
  const name = settingName(ref);
  if (ref.kind === 'mac') {
    const g = T[ref.group as Group] as Record<string, KeyText> | undefined;
    return g?.[ref.field] ?? { label: name, help: '' };
  }
  if (ref.kind === 'app') return APP[ref.field] ?? { label: name, help: '' };
  const f = PROFILE_FIELD[ref.field];
  const p = profileLabel?.(ref.profile) ?? `Profile ${ref.profile}`;
  return f ? { ...f, label: `${p}: ${f.label}` } : { label: name, help: '' };
}

/** The card a setting goes on. */
export function groupOf(ref: SettingRef): string {
  const g = GROUPS.find((x) =>
    ref.kind === 'mac'
      ? x.mac.includes(ref.group)
      : ref.kind === 'app'
        ? x.app?.includes(ref.field)
        : x.airtime === true,
  );
  return g?.title ?? 'Other';
}

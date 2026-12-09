// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage, UpdateNode, UpdateStatus } from '@opennrplus/shared';
import { ago } from './format.js';
import { ANSWER_S, GIVE_UP_S, REASONS, type Tone } from './update-text.js';

/** Where a running update stands for the page (plan 7.1c): one stage at a time. */
export type UpdateStage = 'sending' | 'bringing' | 'ready' | 'installing' | 'done';

/** Something the operator has to decide: what happened, and the way on. */
export interface UpdateAttention {
  tone: 'warn' | 'err';
  title: string;
  text: string;
  /** Install on the nodes that have it; what that means for the others. */
  install: { label: string; note: string } | null;
}

export interface UpdateFlow {
  stage: UpdateStage;
  /** 0 bring to the nodes, 1 install, 2 done: the step shown as current. */
  step: 0 | 1 | 2;
  summary: { text: string; tone: Tone };
  /** The stage's progress, 0-100. */
  percent: number;
  hint: string;
  /** The one action of the stage, if any. */
  action: { kind: 'install' | 'finish'; label: string } | null;
  attention: UpdateAttention | null;
  /** The nodes of the file's model that do not run it: those the update is for. */
  todo: UpdateNode[];
}

const names = (ns: UpdateNode[]) =>
  ns.length <= 3 ? ns.map((n) => n.name).join(', ') : `${ns.length} nodes`;
const plural = (k: number, one: string, many: string) => `${k} ${k === 1 ? one : many}`;
/* "The node has", "All 3 nodes have". */
const every = (k: number, one: string, many: string) =>
  k === 1 ? `The node ${one}` : `All ${k} nodes ${many}`;
const mins = (s: number) => (s < 120 ? `${Math.round(s)} s` : `${Math.round(s / 60)} min`);

/** Install now on those that have it — and what that means for the others. */
function onlyThose(have: UpdateNode[], left: UpdateNode[]): UpdateAttention['install'] {
  if (have.length === 0) return null;
  const [first] = left;
  return {
    label: `Install now on ${names(have)}`,
    note:
      left.length === 1 && first
        ? `${first.name} stays on ${first.firmware ?? 'its firmware'} — you can update it later.`
        : `${names(left)} stay on their firmware — you can update them later.`,
  };
}

const ONLINE_S = 300; // heard within: online

function bringing(
  todo: UpdateNode[],
  have: UpdateNode[],
  waited: number,
  now: number,
): Partial<UpdateFlow> {
  const failed = todo.filter((x) => x.state === 'failed');
  const silent = todo.filter((x) => x.state == null);
  if (failed.length > 0) {
    const why = failed.map((x) => {
      const r = REASONS[x.reason ?? ''] ?? 'an unknown error';
      return failed.length === 1 ? `${r[0]?.toUpperCase()}${r.slice(1)}.` : `${x.name}: ${r}.`;
    });
    return {
      attention: {
        tone: 'err',
        title: `${names(failed)} cannot install this update`,
        text: why.join(' '),
        install: onlyThose(have, failed),
      },
    };
  }
  if (silent.length > 0 && waited >= GIVE_UP_S) {
    const [x] = silent;
    const heardS = x?.seenAt
      ? (now - new Date(x.seenAt).getTime()) / 1000
      : Number.POSITIVE_INFINITY;
    const text =
      silent.length > 1
        ? `They have not started the download in ${mins(waited)}, though the gateway notified them three times. Restart them (switch them off and on): they join again and start the download.`
        : heardS < ONLINE_S
          ? `It is online (last heard ${ago(x?.seenAt)}), but has not started the download in ${mins(waited)}, though the gateway notified it three times. Restart it (switch it off and on): it joins again and starts the download.`
          : `It has not been heard for ${mins(heardS)} — it may be switched off or out of range. Once it is back, it starts the download by itself.`;
    return {
      attention: {
        tone: 'warn',
        title: `${names(silent)} ${silent.length === 1 ? 'has' : 'have'} not started the download`,
        text,
        install: onlyThose(have, silent),
      },
    };
  }
  if (silent.length > 0 && waited >= ANSWER_S) {
    return {
      hint: `${names(silent)} ${silent.length === 1 ? 'has' : 'have'} not started the download yet. Nodes that sleep start at their next wake-up, and the gateway notifies them again within 5 minutes — nothing to do.`,
    };
  }
  return {};
}

export function updateFlow(st: UpdateStatus, file: FirmwareImage, now: number): UpdateFlow {
  const targets = st.nodes.filter((n) => !n.passesOn);
  const todo = targets.filter((n) => n.firmware !== file.version);
  const n = todo.length;
  const since = st.since ? new Date(st.since) : null;
  const waited = since ? (now - since.getTime()) / 1000 : 0;
  const gwHas = st.gateways.some((g) => g.stored && g.imageId === file.imageId);
  const have = todo.filter((x) => x.state === 'has_file');
  const base = { todo, action: null, attention: null } as const;

  if (n === 0) {
    return {
      ...base,
      stage: 'done',
      step: 2,
      summary: { text: `${every(targets.length, 'runs', 'run')} ${file.version}`, tone: 'ok' },
      percent: 100,
      hint: 'The update is done.',
      action: { kind: 'finish', label: 'Finish' },
    };
  }
  if (st.step === 'installing') {
    const done = targets.length - n;
    return {
      ...base,
      stage: 'installing',
      step: 1,
      summary: {
        text: `${done} of ${plural(targets.length, 'node runs', 'nodes run')} ${file.version}`,
        tone: 'live',
      },
      percent: Math.round((done * 100) / targets.length),
      hint: 'The nodes install the firmware and restart, about a minute each. A node that does not come back with it returns to its old firmware by itself.',
    };
  }
  if (!gwHas) {
    return {
      ...base,
      stage: 'sending',
      step: 0,
      summary: { text: 'The firmware is on its way to the gateway', tone: 'live' },
      percent: 0,
      hint: 'The gateway stores and checks it, then notifies its nodes.',
    };
  }
  if (have.length === n) {
    return {
      ...base,
      stage: 'ready',
      step: 1,
      summary: { text: `${every(n, 'has', 'have')} downloaded the firmware`, tone: 'ok' },
      percent: 100,
      hint: 'Install it on all of them together. A node that does not come back with it returns to its old firmware by itself.',
      action: { kind: 'install', label: `Install on ${plural(n, 'node', 'nodes')}` },
    };
  }
  const got = todo.reduce(
    (s, x) => s + (x.state === 'has_file' ? 100 : x.state === 'receiving' ? x.percent : 0),
    0,
  );
  return {
    ...base,
    stage: 'bringing',
    step: 0,
    summary: {
      text: `${have.length} of ${plural(n, 'node has', 'nodes have')} downloaded the firmware`,
      tone: 'live',
    },
    percent: Math.round(got / n),
    hint: 'The nodes download the new firmware one after the other, a few seconds each, and keep running the old one meanwhile. Nodes that sleep start at their next wake-up.',
    ...bringing(todo, have, waited, now),
  };
}

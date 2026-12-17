// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage, UpdateNode, UpdateStatus } from '@opennrplus/shared';
import { ago } from './format.js';
import {
  ANSWER_S,
  GIVE_UP_S,
  modelName,
  REASONS,
  type Tone,
  UNREACHABLE_S,
} from './update-text.js';

/** Where a running update stands for the page: one stage at a time. */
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
  action: { kind: 'install'; label: string } | null;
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
  const heardS = (x: UpdateNode) =>
    x.seenAt ? (now - new Date(x.seenAt).getTime()) / 1000 : Number.POSITIVE_INFINITY;
  const gone = silent.filter((x) => heardS(x) >= UNREACHABLE_S);
  if (gone.length > 0) {
    const one = gone.length === 1;
    const longest = Math.max(...gone.map(heardS));
    return {
      attention: {
        tone: 'warn',
        title: `${names(gone)} ${one ? 'is' : 'are'} not reachable`,
        text: `${one ? 'It has' : 'They have'} not been heard ${Number.isFinite(longest) ? `for ${mins(longest)}` : 'yet'} — switched off, out of range, or ${one ? 'its' : 'their'} router restarted. ${one ? 'It starts the download by itself once it is' : 'They start the download by themselves once they are'} back.`,
        install: onlyThose(have, gone),
      },
    };
  }
  if (silent.length > 0 && waited >= GIVE_UP_S) {
    const [x] = silent;
    const text =
      silent.length > 1
        ? `They are online, but have not started the download in ${mins(waited)}, though the gateway notified them again. Restart them (switch them off and on): they join again and start the download.`
        : `It is online (last heard ${ago(x?.seenAt)}), but has not started the download in ${mins(waited)}, though the gateway notified it again. Restart it (switch it off and on): it joins again and starts the download.`;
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

/* Installing: a node that has the file but has not begun for minutes. */
function installing(todo: UpdateNode[], waited: number, now: number): Partial<UpdateFlow> {
  const heardS = (x: UpdateNode) =>
    x.seenAt ? (now - new Date(x.seenAt).getTime()) / 1000 : Number.POSITIVE_INFINITY;
  const gone = todo.filter((x) => heardS(x) >= UNREACHABLE_S);
  const late = todo.filter((x) => x.state === 'has_file' && heardS(x) < UNREACHABLE_S);
  if (gone.length > 0) {
    const one = gone.length === 1;
    return {
      attention: {
        tone: 'warn',
        title: `${names(gone)} ${one ? 'is' : 'are'} not reachable`,
        text: `${one ? 'It installs' : 'They install'} the firmware once ${one ? 'it is' : 'they are'} back: switched off, out of range, or ${one ? 'its' : 'their'} router restarted.`,
        install: null,
      },
    };
  }
  if (late.length > 0 && waited >= GIVE_UP_S) {
    const one = late.length === 1;
    return {
      attention: {
        tone: 'warn',
        title: `${names(late)} ${one ? 'has' : 'have'} not installed the firmware`,
        text: `${one ? 'It is' : 'They are'} online and ${one ? 'has' : 'have'} the firmware, but ${one ? 'has' : 'have'} not started installing in ${mins(waited)}. Restart ${one ? 'it' : 'them'} (switch off and on): ${one ? 'it joins' : 'they join'} again and ${one ? 'installs' : 'install'} it.`,
        install: null,
      },
    };
  }
  return {};
}

/**
 * `alsoDone`: other models of this version whose nodes all run it — at the
 * end of an update for several models the summary counts them too.
 */
export function updateFlow(
  st: UpdateStatus,
  file: FirmwareImage,
  now: number,
  alsoDone: { hwModel: number; nodes: number }[] = [],
): UpdateFlow {
  // Not a node that passes it on: another model's, or another product's file.
  const targets = st.nodes.filter((n) => !n.passesOn && !n.notItsFile);
  const todo = targets.filter((n) => n.firmware !== file.version);
  const n = todo.length;
  const since = st.since ? new Date(st.since) : null;
  const waited = since ? (now - since.getTime()) / 1000 : 0;
  const gwHas = st.gateways.some((g) => g.stored && g.imageId === file.imageId);
  const have = todo.filter((x) => x.state === 'has_file');
  const base = { todo, action: null, attention: null } as const;

  if (n === 0) {
    // With a model still to come the backend starts its file by itself:
    // finishing here would end the update before that model's turn.
    const [then] = st.next;
    const all = [{ hwModel: file.hwModel, nodes: targets.length }, ...alsoDone];
    const total = all.reduce((k, m) => k + m.nodes, 0);
    const each = all
      .map((m) => `${modelName(m.hwModel)}: ${plural(m.nodes, 'node', 'nodes')}`)
      .join('; ');
    return {
      ...base,
      stage: 'done',
      step: 2,
      summary: { text: `${every(total, 'runs', 'run')} ${file.version}`, tone: 'ok' },
      percent: 100,
      hint: then
        ? `The update of ${modelName(then.hwModel)} starts next.`
        : alsoDone.length
          ? `The update is done. ${each}.`
          : 'The update is done.',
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
      ...installing(todo, waited, now),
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

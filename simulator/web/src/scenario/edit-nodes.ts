// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Edits of the nodes: each changes the node's own line, and the lines
// that name the node (its faults, a `send`, a `status`) when it is renamed
// or removed. Nothing else moves.

import { type Cmd, fmtMetres } from './lines';
import { insert, remove, replace, type Scenario, setupEnd } from './model';
import { freeName } from './query';

const nodeLine = (sc: Scenario, name: string) =>
  sc.lines.findIndex((l) => l.cmd.k === 'node' && l.cmd.name === name);

/** Where a new node goes: after the last node of the setup, else before `start`. */
function nodeSlot(sc: Scenario): number {
  const end = setupEnd(sc);
  let at = -1;
  sc.lines.forEach((l, i) => {
    if (l.cmd.k === 'node' && i < end) at = i;
  });
  return at >= 0 ? at + 1 : end;
}

/** A new node of this kind (`node`, `sink` or a kind's name) at x, y. */
export function addNode(
  sc: Scenario,
  x: number,
  y: number,
  kind: string,
): { sc: Scenario; name: string } {
  const name = freeName(sc, kind);
  const c: Cmd = {
    k: 'node',
    name,
    x: fmtMetres(x),
    y: fmtMetres(y),
    kind: kind === 'node' ? null : kind,
    rest: [],
  };
  return { sc: insert(sc, nodeSlot(sc), [c]), name };
}

export function moveNode(sc: Scenario, name: string, x: number, y: number): Scenario {
  const i = nodeLine(sc, name);
  const c = sc.lines[i]?.cmd;
  if (c?.k !== 'node') return sc;
  return replace(sc, i, { ...c, x: fmtMetres(x), y: fmtMetres(y) });
}

/** Its kind: `node` (written without one), `sink`, or a kind's name. */
export function setNodeKind(sc: Scenario, name: string, kind: string): Scenario {
  const i = nodeLine(sc, name);
  const c = sc.lines[i]?.cmd;
  if (c?.k !== 'node') return sc;
  const rest = kind === 'node' ? [] : c.rest;
  return replace(sc, i, { ...c, kind: kind === 'node' && rest.length === 0 ? null : kind, rest });
}

/** The words of a line that name a node: [index, …] in its words. */
function namedAt(c: Cmd, name: string): number[] {
  switch (c.k) {
    case 'off':
    case 'on':
    case 'move':
    case 'sleepy':
      return c.name === name ? [1] : [];
    case 'other': {
      const w = c.words;
      if (w[0] === 'status' || w[0] === 'gpio') return w[1] === name ? [1] : [];
      if (w[0] === 'send') return [1, 2].filter((j) => w[j] === name);
      return [];
    }
    default:
      return [];
  }
}

export function renameNode(sc: Scenario, from: string, to: string): Scenario {
  const i = nodeLine(sc, from);
  const c = sc.lines[i]?.cmd;
  if (c?.k !== 'node' || from === to || nodeLine(sc, to) >= 0) return sc;
  let out = replace(sc, i, { ...c, name: to });
  out.lines.forEach((l, j) => {
    const at = namedAt(l.cmd, from);
    if (at.length === 0) return;
    const lc = l.cmd;
    if (lc.k === 'other') {
      const w = lc.words.map((x, n) => (at.includes(n) ? to : x));
      out = replace(out, j, { k: 'other', words: w });
    } else if ('name' in lc) {
      out = replace(out, j, { ...lc, name: to } as Cmd);
    }
  });
  return out;
}

/** Without the node, its faults and the lines that name it. */
export function removeNode(sc: Scenario, name: string): Scenario {
  const i = nodeLine(sc, name);
  if (i < 0) return sc;
  const gone = [i];
  sc.lines.forEach((l, j) => {
    if (namedAt(l.cmd, name).length > 0) gone.push(j);
  });
  return remove(sc, gone);
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The scenario is the model (doc/simulator/web.org): its lines, each with
// what it says. Reading keeps every line's text; writing joins them again,
// so a line the editor did not change comes back exactly as it was. An
// edit replaces, inserts or removes whole lines.

import { type Cmd, type CmdOf, format, parse } from './lines';

export interface Line {
  readonly text: string;
  readonly cmd: Cmd;
}

export interface Scenario {
  readonly lines: readonly Line[];
}

export function read(text: string): Scenario {
  return { lines: text.split('\n').map((t) => ({ text: t, cmd: parse(t) })) };
}

export function write(sc: Scenario): string {
  return sc.lines.map((l) => l.text).join('\n');
}

const line = (c: Cmd): Line => ({ text: format(c), cmd: c });

/** Line i says c now. */
export function replace(sc: Scenario, i: number, c: Cmd): Scenario {
  const lines = sc.lines.slice();
  lines[i] = line(c);
  return { lines };
}

/** These commands as new lines before line i (at the end: i = length). */
export function insert(sc: Scenario, i: number, cs: Cmd[]): Scenario {
  const lines = sc.lines.slice();
  // A text that ends with a newline has an empty last line: new lines go
  // before it, so the text keeps ending with one.
  const end =
    lines.length > 0 && lines[lines.length - 1]!.text === '' ? lines.length - 1 : lines.length;
  lines.splice(Math.min(i, end), 0, ...cs.map(line));
  return { lines };
}

/** Without these lines. */
export function remove(sc: Scenario, is: number[]): Scenario {
  const gone = new Set(is);
  return { lines: sc.lines.filter((_, i) => !gone.has(i)) };
}

/** The lines that say a command of kind k, with their index. */
export function find<K extends Cmd['k']>(sc: Scenario, k: K): { i: number; c: CmdOf<K> }[] {
  const out: { i: number; c: CmdOf<K> }[] = [];
  sc.lines.forEach((l, i) => {
    if (l.cmd.k === k) out.push({ i, c: l.cmd as CmdOf<K> });
  });
  return out;
}

/** The first line of kind k, -1: none. */
export function first(sc: Scenario, k: Cmd['k']): number {
  return sc.lines.findIndex((l) => l.cmd.k === k);
}

/** Where the network is switched on (`start`), -1: never. */
export function startAt(sc: Scenario): number {
  return first(sc, 'start');
}

/** Where the setup ends: the first line that is a step of the run. */
export function setupEnd(sc: Scenario): number {
  const s = startAt(sc);
  const r = first(sc, 'run');
  const ends = [s, r].filter((i) => i >= 0);
  return ends.length > 0 ? Math.min(...ends) : sc.lines.length;
}

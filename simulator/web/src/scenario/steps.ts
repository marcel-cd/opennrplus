// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The run of a scenario as steps in simulated time: from `start` on,
// every line that is not part of the setup, at the time it is taken —
// the sum of the `run` lines before it.

import { type Cmd, cnum } from './lines';
import type { Scenario } from './model';

/** forming: before the measurement starts; measured: between mark and report. */
export type Phase = 'forming' | 'measured' | null;

export interface Step {
  i: number; // its line
  t: number; // ms of simulated time when it is taken
  c: Cmd;
  phase: Phase; // of a `run`
}

const SETUP = new Set<Cmd['k']>([
  'blank',
  'comment',
  'world',
  'reset',
  'kind',
  'set',
  'conf',
  'power',
  'node',
]);

/** The ms of a `run` line, as the engine takes them (uint32). */
export function runMs(c: Cmd): number {
  return c.k === 'run' ? cnum(c.ms) >>> 0 : 0;
}

export function steps(sc: Scenario): { list: Step[]; end: number } {
  const begin = sc.lines.findIndex((l) => l.cmd.k === 'start' || l.cmd.k === 'run');
  const hasMark = sc.lines.some((l) => l.cmd.k === 'mark');
  const list: Step[] = [];
  let t = 0;
  let measuring = false;
  let marked = false;
  sc.lines.forEach((l, i) => {
    const c = l.cmd;
    if (c.k === 'blank' || c.k === 'comment') return;
    if (SETUP.has(c.k) && (begin < 0 || i < begin)) return;
    let phase: Phase = null;
    if (c.k === 'mark') measuring = marked = true;
    if (c.k === 'report') measuring = false;
    if (c.k === 'run') phase = measuring ? 'measured' : hasMark && !marked ? 'forming' : null;
    list.push({ i, t, c, phase });
    t += runMs(c);
  });
  return { list, end: t };
}

/** Simulated time as people read it: 45 s, 10 min, 1 h 5 min, 2:30 min. */
export function fmtTime(ms: number): string {
  const s = Math.round(ms / 100) / 10;
  if (s < 60) return `${s} s`;
  const whole = Math.round(s);
  const h = Math.floor(whole / 3600);
  const m = Math.floor((whole % 3600) / 60);
  const r = whole % 60;
  if (h > 0) return `${h} h${m ? ` ${m} min` : ''}${r ? ` ${r} s` : ''}`;
  return r ? `${m} min ${r} s` : `${m} min`;
}

/** A clock for a time line: 0:00, 10:00, 1:05:00. */
export function fmtClock(ms: number): string {
  const s = Math.floor(ms / 1000);
  const h = Math.floor(s / 3600);
  const mm = String(Math.floor((s % 3600) / 60)).padStart(h > 0 ? 2 : 1, '0');
  const ss = String(s % 60).padStart(2, '0');
  return h > 0 ? `${h}:${mm}:${ss}` : `${mm}:${ss}`;
}

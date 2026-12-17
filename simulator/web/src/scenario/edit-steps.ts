// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Edits of the run: how long a `run` lasts, a fault or a mark at a time
// (the `run` it falls into is split in two), the results and the limits.

import type { Cmd } from './lines';
import { insert, replace, type Scenario } from './model';
import { runMs, steps } from './steps';

export function setRun(sc: Scenario, i: number, ms: number): Scenario {
  return sc.lines[i]?.cmd.k === 'run'
    ? replace(sc, i, { k: 'run', ms: String(Math.max(0, Math.round(ms))) })
    : sc;
}

/**
 * The command at ms of simulated time: inside a run, the run is split; at
 * a run's start, before that run; after the end, a run up to it first.
 */
export function addAt(sc: Scenario, ms: number, c: Cmd): Scenario {
  const { list, end } = steps(sc);
  const t = Math.max(0, Math.round(ms));
  for (const s of list) {
    if (s.c.k !== 'run') continue;
    const len = runMs(s.c);
    if (t === s.t) return insert(sc, s.i, [c]);
    if (t > s.t && t < s.t + len) {
      const split = replace(sc, s.i, { k: 'run', ms: String(t - s.t) });
      return insert(split, s.i + 1, [c, { k: 'run', ms: String(s.t + len - t) }]);
    }
  }
  const tail: Cmd[] = t > end ? [{ k: 'run', ms: String(t - end) }, c] : [c];
  return insert(sc, sc.lines.length, tail);
}

/** A `report` at the end. */
export function addReport(sc: Scenario): Scenario {
  return insert(sc, sc.lines.length, [{ k: 'report' }]);
}

/** A limit, after the last report and its limits (a report first if none). */
export function addLimit(sc: Scenario, what: string, op: string, limit: number): Scenario {
  const c: Cmd = { k: 'expect', what, op, limit: String(Math.round(limit)) };
  let rep = -1;
  sc.lines.forEach((l, i) => {
    if (l.cmd.k === 'report') rep = i;
  });
  if (rep < 0) return insert(addReport(sc), sc.lines.length + 1, [c]);
  let at = rep + 1;
  while (at < sc.lines.length && sc.lines[at]!.cmd.k === 'expect') at++;
  return insert(sc, at, [c]);
}

export function setLimit(
  sc: Scenario,
  i: number,
  what: string,
  op: string,
  limit: number,
): Scenario {
  return sc.lines[i]?.cmd.k === 'expect'
    ? replace(sc, i, { k: 'expect', what, op, limit: String(Math.round(limit)) })
    : sc;
}

/** What `expect` can test (eng_report.c), in plain words. */
export const LIMITS: readonly { what: string; label: string }[] = [
  { what: 'delivered_pm', label: 'Reports delivered (per mille)' },
  { what: 'lat_p95', label: 'Latency, 95 % within (ms)' },
  { what: 'lat_max', label: 'Latency, longest (ms)' },
  { what: 'linked', label: 'Nodes linked' },
  { what: 'unlinked', label: 'Nodes without a way to the gateway' },
  { what: 'up_s', label: 'Every node had its way after (s)' },
  { what: 'lost', label: 'Reports lost' },
  { what: 'problems', label: 'Problems' },
  { what: 'hints', label: 'Hints' },
  { what: 'routers', label: 'Routers' },
  { what: 'deepest', label: 'Deepest node (hops)' },
];

export const limitLabel = (what: string) => LIMITS.find((l) => l.what === what)?.label ?? what;

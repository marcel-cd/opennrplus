// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// What a run feeds the engine: the settings file's lines, then the
// scenario's, one eng_exec() each — as `onrp-sim <settings file>
// <scenario>` does (eng_cli.c), so the page gives the events the command
// line gives. Two things the command line does are done the same way:
//
//  - it reads a line in pieces of at most 159 octets (fgets() into 160),
//    and runs each piece as a command;
//  - nothing else: a `run` is cut into steps of RUN_STEP_MS here only so
//    the map moves while it runs. The engine runs time in steps of 100 ms
//    and looks at the traffic after each (net_run(), eng_net.c), so steps
//    of a multiple of 100 ms give the same events as the run in one.

import { words } from '../scenario/lines';

export const RUN_STEP_MS = 2000;
const PIECE = 159;

export interface Feed {
  cmd: string; // what goes to eng_exec()
  line: number; // its line in the scenario, or in the settings file
  settings: boolean; // a line of the settings file
  ms: number; // simulated time it runs (a `run`)
}

const enc = new TextEncoder();
const dec = new TextDecoder();

/** A line as the command line takes it: in pieces of 159 octets. */
export function pieces(text: string): string[] {
  const b = enc.encode(text);
  if (b.length + 1 <= PIECE) return [text];
  const out: string[] = [];
  for (let at = 0; at < b.length; at += PIECE) out.push(dec.decode(b.subarray(at, at + PIECE)));
  return out;
}

/** A `run` the page may cut: plain decimal ms that fit the engine's uint32. */
function runOf(cmd: string): number | null {
  const w = words(cmd);
  if (w[0] !== 'run' || w[1] === undefined || !/^(0|[1-9][0-9]*)$/.test(w[1])) return null;
  const ms = Number(w[1]);
  return ms <= 0xffffffff ? ms : null;
}

function feedsOf(text: string, settings: boolean): Feed[] {
  const out: Feed[] = [];
  text.split('\n').forEach((l, line) => {
    for (const cmd of pieces(l)) {
      const ms = runOf(cmd);
      if (ms === null || ms <= RUN_STEP_MS) {
        out.push({ cmd, line, settings, ms: ms ?? 0 });
        continue;
      }
      for (let left = ms; left > 0; left -= RUN_STEP_MS) {
        const step = Math.min(left, RUN_STEP_MS);
        out.push({ cmd: `run ${step}`, line, settings, ms: step });
      }
    }
  });
  return out;
}

/** The engine's calls of a run: the settings file, then the scenario. */
export function plan(scenario: string, settingsFile: string): Feed[] {
  return [...feedsOf(settingsFile, true), ...feedsOf(scenario, false)];
}

/** The simulated time a plan runs, ms. */
export const planMs = (feeds: readonly Feed[]) => feeds.reduce((s, f) => s + f.ms, 0);

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A plan fed to the engine, one call after the other, each call's events
// taken right after it (eng_out(): what happened since the last call). The
// worker runs it in the browser; the test runs it in Node.js against the
// command line.

import type { SimModule } from 'onrp-sim';
import type { Feed } from './plan';

export interface Engine {
  exec(cmd: string): number;
  out(): string;
}

export const engineOf = (m: SimModule): Engine => ({
  exec: m.cwrap('eng_exec', 'number', ['string']),
  out: m.cwrap('eng_out', 'string', []),
});

/** The events of one call: which feed, and its event lines' text. */
export interface Chunk {
  f: number;
  text: string;
}

/**
 * Feeds from..to-1; calls back with each call's events (when it gave any).
 * Returns how many calls the engine refused.
 */
export function feed(
  e: Engine,
  feeds: readonly Feed[],
  from: number,
  to: number,
  each: (c: Chunk) => void,
): number {
  let bad = 0;
  for (let f = from; f < to && f < feeds.length; f++) {
    bad += e.exec(feeds[f]!.cmd) !== 0 ? 1 : 0;
    const text = e.out();
    if (text !== '') each({ f, text });
  }
  return bad;
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A run in a Web Worker of its own: a fresh engine (its own WebAssembly
// instance: a world from nothing, as a new onrp-sim process), the plan fed
// call by call, the events sent to the page every few tens of ms so the map
// moves. The page stops a run by ending the worker.

import createSim from 'onrp-sim';
import wasmUrl from '../../../engine/build/onrp-sim.wasm?url';
import { type Chunk, engineOf, feed } from './exec';
import type { Feed } from './plan';
import type { FromWorker, ToWorker } from './protocol';

const ctx = self as unknown as {
  postMessage(m: FromWorker): void;
  onmessage: ((m: MessageEvent<ToWorker>) => void) | null;
};

const EVERY_MS = 40;

async function go(feeds: Feed[]): Promise<void> {
  const t0 = performance.now();
  const engine = engineOf(await createSim({ locateFile: () => wasmUrl }));
  let chunks: Chunk[] = [];
  let ms = 0;
  let bad = 0;
  let sent = performance.now();
  for (let f = 0; f < feeds.length; f++) {
    bad += feed(engine, feeds, f, f + 1, (c) => chunks.push(c));
    ms += feeds[f]!.ms;
    if (performance.now() - sent >= EVERY_MS) {
      ctx.postMessage({ k: 'batch', chunks, done: f + 1, ms, bad });
      chunks = [];
      sent = performance.now();
    }
  }
  ctx.postMessage({ k: 'batch', chunks, done: feeds.length, ms, bad });
  ctx.postMessage({ k: 'end', wallMs: performance.now() - t0 });
}

ctx.onmessage = (m) => {
  go(m.data.feeds).catch((e: unknown) => {
    ctx.postMessage({ k: 'fail', s: e instanceof Error ? e.message : String(e) });
  });
};

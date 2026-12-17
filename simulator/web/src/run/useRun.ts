// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A run from the page: its worker started with the plan, its batches
// folded into the map's network and the results, stopped at any time.
// A run that ends — done, stopped or failed — is kept with its text.

import { useCallback, useEffect, useRef, useState } from 'react';
import { SETTINGS_FILE } from '../scenario/settings';
import { parseEvents } from './events';
import { applyCmd, applyEvents, emptyLive, type Live, liveKinds, snapshot } from './live';
import { type Feed, plan, planMs } from './plan';
import type { FromWorker } from './protocol';
import { Gather, type Outcome } from './results';

export type RunStatus = 'running' | 'done' | 'stopped' | 'failed';

export interface RunRecord {
  id: number;
  name: string; // the scenario's
  text: string; // what ran
  started: Date;
  status: RunStatus;
  ms: number; // simulated so far
  totalMs: number;
  wallMs: number;
  live: Live;
  outcome: Outcome;
  events: string[]; // the engine's output, in pieces (cut at EVENTS_MAX)
  failure?: string;
}

const EVENTS_MAX = 32 << 20; // characters of output kept for its download
let nextId = 1;

export function useRun(onEnd: (r: RunRecord) => void) {
  const [run, setRun] = useState<RunRecord | null>(null);
  const worker = useRef<Worker | null>(null);
  const current = useRef<RunRecord | null>(null);
  const endRef = useRef(onEnd);
  endRef.current = onEnd;

  const show = useCallback((r: RunRecord) => {
    current.current = r;
    setRun(r);
  }, []);

  const stop = useCallback(() => {
    const r = current.current;
    if (r?.status !== 'running') return;
    worker.current?.terminate();
    worker.current = null;
    const done: RunRecord = { ...r, status: 'stopped' };
    show(done);
    endRef.current(done);
  }, [show]);

  const start = useCallback(
    (text: string, name: string) => {
      worker.current?.terminate();
      const feeds: Feed[] = plan(text, SETTINGS_FILE.text);
      const ks = liveKinds(text);
      const live = emptyLive();
      const gather = new Gather();
      const events: string[] = [];
      let kept = 0;
      let taken = 0;
      const t0 = performance.now();
      let rec: RunRecord = {
        id: nextId++,
        name,
        text,
        started: new Date(),
        status: 'running',
        ms: 0,
        totalMs: planMs(feeds),
        wallMs: 0,
        live: snapshot(live),
        outcome: gather.outcome(),
        events,
      };
      const w = new Worker(new URL('./worker.ts', import.meta.url), { type: 'module' });
      worker.current = w;
      const finish = (status: RunStatus, failure?: string) => {
        w.terminate();
        if (worker.current === w) worker.current = null;
        rec = { ...rec, status, failure, wallMs: performance.now() - t0 };
        show(rec);
        endRef.current(rec);
      };
      w.onmessage = (m: MessageEvent<FromWorker>) => {
        const d = m.data;
        if (d.k === 'fail') return finish('failed', d.s);
        if (d.k === 'end') return finish('done');
        const byFeed = new Map(d.chunks.map((c) => [c.f, c.text]));
        for (; taken < d.done; taken++) {
          const f = feeds[taken]!;
          const out = byFeed.get(taken) ?? '';
          const evs = out ? parseEvents(out) : [];
          const refused = evs.some((e) => e.ev === 'err');
          if (!f.settings && !refused) applyCmd(live, f.cmd, ks);
          applyEvents(live, evs);
          gather.add(evs, f);
          if (out && kept < EVENTS_MAX) {
            events.push(out);
            kept += out.length;
          }
        }
        live.t = Math.max(live.t, d.ms);
        rec = { ...rec, ms: d.ms, wallMs: performance.now() - t0 };
        rec = { ...rec, live: snapshot(live), outcome: gather.outcome() };
        show(rec);
      };
      w.onerror = (e) => finish('failed', e.message || 'the engine did not load');
      w.postMessage({ feeds });
      show(rec);
    },
    [show],
  );

  useEffect(() => () => worker.current?.terminate(), []);

  return { run, start, stop, running: run?.status === 'running' };
}

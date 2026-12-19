// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The results of a run: each `report` (summary, limits, findings, each
// node, each channel) and each `state`, picked by its time; the messages
// of the whole run.

import { useEffect, useState } from 'react';
import type { Report, Snapshot } from '../../run/results';
import type { RunRecord } from '../../run/useRun';
import { fmtClock } from '../../scenario/steps';
import { MsgTable } from './MsgTable';
import { NodeTable } from './NodeTable';
import { StateTable } from './StateTable';
import { Cards, Channels, Findings, Limits } from './Summary';

export type Shot = { id: string; t: number; label: string } & (
  | { k: 'report'; r: Report }
  | { k: 'state'; s: Snapshot }
);

/** A run's reports and states, in their order in time. */
export function shotsOf(run: RunRecord): Shot[] {
  const rs: Shot[] = run.outcome.reports.map((r, n) => ({
    id: `r${n}`,
    t: r.t,
    k: 'report',
    r,
    label: `Results ${n + 1}: ${fmtClock(r.t - r.summary.span_s * 1000)} to ${fmtClock(r.t)}`,
  }));
  const ss: Shot[] = run.outcome.states.map((s, n) => ({
    id: `s${n}`,
    t: s.t,
    k: 'state',
    s,
    label: `State at ${fmtClock(s.t)}`,
  }));
  return [...rs, ...ss].sort((a, b) => a.t - b.t);
}

export function ShotView({ shot, battery }: { shot: Shot; battery: boolean }) {
  if (shot.k === 'state') {
    return (
      <section className="block">
        <h3>Each node at {fmtClock(shot.t)}</h3>
        <StateTable nodes={shot.s.nodes} />
      </section>
    );
  }
  const r = shot.r;
  return (
    <>
      <Cards s={r.summary} />
      <Limits limits={r.limits} />
      <Findings findings={r.findings} />
      <section className="block">
        <h3>Each node</h3>
        <NodeTable nodes={r.nodes} battery={battery} />
      </section>
      <Channels channels={r.channels} />
    </>
  );
}

interface Props {
  run: RunRecord | null;
  stale: boolean;
  battery: boolean;
}

export function ResultsView({ run, stale, battery }: Props) {
  const shots = run ? shotsOf(run) : [];
  const [pick, setPick] = useState<string | null>(null);
  const runId = run?.id;
  // biome-ignore lint/correctness/useExhaustiveDependencies: a new run starts at its first results
  useEffect(() => setPick(null), [runId]);
  if (!run) return <p className="empty">Run the scenario to see its results here.</p>;
  const first = shots.find((s) => s.k === 'report') ?? shots[shots.length - 1];
  const shot = shots.find((s) => s.id === pick) ?? first;
  return (
    <div className="results">
      {stale ? (
        <p className="note">
          These results are of the text before your last changes: run it again.
        </p>
      ) : null}
      {run.outcome.limits.length > 0 ? <Limits limits={run.outcome.limits} /> : null}
      {run.outcome.messages.length > 0 ? <MsgTable rows={run.outcome.messages} /> : null}
      {shots.length === 0 ? (
        <p className="empty">
          {run.status === 'running'
            ? 'Results come with the scenario’s report.'
            : 'This run wrote no results: the scenario has no report (add “Results of the measurement” in Run).'}
        </p>
      ) : (
        <>
          {shots.length > 1 ? (
            <div className="shot-pick">
              {shots.map((s) => (
                <button
                  key={s.id}
                  type="button"
                  aria-pressed={s.id === shot?.id}
                  onClick={() => setPick(s.id)}
                >
                  {s.label}
                </button>
              ))}
            </div>
          ) : (
            <h3 className="shot-title">{shot?.label}</h3>
          )}
          {shot ? <ShotView shot={shot} battery={battery} /> : null}
        </>
      )}
    </div>
  );
}

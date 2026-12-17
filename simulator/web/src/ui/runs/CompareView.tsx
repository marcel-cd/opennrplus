// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Two runs compared (doc/simulator/web.org, "Two runs compared"): their
// results side by side — the summary, the limits, the findings, each node —
// and how their texts differ.

import { useState } from 'react';
import { findingSets, limitPairs, rows, SUMMARY_FIELDS } from '../../run/compare';
import type { Finding } from '../../run/events';
import type { RunRecord } from '../../run/useRun';
import { limitLabel } from '../../scenario/edit-steps';
import { fmtClock } from '../../scenario/steps';
import { OP_WORDS } from '../results/Summary';
import { CompareNodes } from './CompareNodes';
import { TextDiff } from './TextDiff';

export const runLabel = (r: RunRecord) =>
  `Run ${r.id}: ${r.name}, ${r.started.toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' })}`;

function FindingList({ title, fs }: { title: string; fs: Finding[] }) {
  if (fs.length === 0) return null;
  return (
    <>
      <h4>{title}</h4>
      <ul className="findings">
        {fs.map((f) => (
          <li key={f.s} className={f.level}>
            <span className="badge">{f.level === 'problem' ? 'Problem' : 'Hint'}</span>
            <span>{f.s}</span>
          </li>
        ))}
      </ul>
    </>
  );
}

export function CompareView({ a, b }: { a: RunRecord; b: RunRecord }) {
  const n = Math.min(a.outcome.reports.length, b.outcome.reports.length);
  const [k, setK] = useState(0);
  const at = Math.min(k, Math.max(0, n - 1));
  const ra = a.outcome.reports[at];
  const rb = b.outcome.reports[at];
  return (
    <div className="compare">
      <div className="compare-head">
        <span className="side a">First: {runLabel(a)}</span>
        <span className="side b">Second: {runLabel(b)}</span>
      </div>
      {n === 0 ? (
        <p className="note">
          One of the two runs wrote no results (no report): only their texts can be compared.
        </p>
      ) : (
        <>
          {n > 1 ? (
            <div className="shot-pick">
              {Array.from({ length: n }, (_, j) => (
                // biome-ignore lint/suspicious/noArrayIndexKey: reports keep their order
                <button key={j} type="button" aria-pressed={j === at} onClick={() => setK(j)}>
                  Results {j + 1} (at {fmtClock(a.outcome.reports[j]!.t)})
                </button>
              ))}
            </div>
          ) : null}
          <section className="block">
            <h3>Summary</h3>
            <table className="sort-table compare-sum">
              <thead>
                <tr>
                  <th scope="col">Of the measurement</th>
                  <th scope="col" className="num">
                    First
                  </th>
                  <th scope="col" className="num">
                    Second
                  </th>
                </tr>
              </thead>
              <tbody>
                {rows(SUMMARY_FIELDS, ra?.summary, rb?.summary).map((r) => (
                  <tr key={r.field.key} className={r.diff ? 'changed' : undefined}>
                    <th scope="row">{r.field.label}</th>
                    <td
                      className={`num${r.winner === 'a' ? ' better' : r.winner === 'b' ? ' worse' : ''}`}
                    >
                      {String(r.a ?? '—')}
                    </td>
                    <td
                      className={`num${r.winner === 'b' ? ' better' : r.winner === 'a' ? ' worse' : ''}`}
                    >
                      {String(r.b ?? '—')}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </section>
          <Limits a={ra?.limits ?? []} b={rb?.limits ?? []} />
          <Findings a={ra?.findings ?? []} b={rb?.findings ?? []} />
          <CompareNodes a={ra?.nodes ?? []} b={rb?.nodes ?? []} />
        </>
      )}
      <section className="block">
        <h3>The texts: the first → the second</h3>
        <TextDiff a={a.text} b={b.text} />
      </section>
    </div>
  );
}

function Limits({
  a,
  b,
}: {
  a: RunRecord['outcome']['limits'];
  b: RunRecord['outcome']['limits'];
}) {
  const ps = limitPairs(a, b);
  if (ps.length === 0) return null;
  const v = (e?: { value: number; ok: boolean }) => (e ? `${e.value} ${e.ok ? '✓' : '✗'}` : '—');
  return (
    <section className="block">
      <h3>Limits</h3>
      <ul className="limits">
        {ps.map((p) => {
          const [what, op, limit] = p.key.split(' ');
          return (
            <li key={p.key} className={p.a?.ok === p.b?.ok ? undefined : 'changed'}>
              <span>
                {limitLabel(what ?? '')}: {OP_WORDS[op ?? ''] ?? op} {limit}
              </span>
              <span className="val">
                {v(p.a)} → {v(p.b)}
              </span>
            </li>
          );
        })}
      </ul>
    </section>
  );
}

function Findings({ a, b }: { a: Finding[]; b: Finding[] }) {
  const f = findingSets(a, b);
  return (
    <section className="block">
      <h3>Findings</h3>
      {f.onlyA.length + f.onlyB.length === 0 ? (
        <p className="hint">The same findings in both ({f.both.length}).</p>
      ) : null}
      <FindingList title="Only in the first" fs={f.onlyA} />
      <FindingList title="Only in the second" fs={f.onlyB} />
      {f.onlyA.length + f.onlyB.length > 0 ? <FindingList title="In both" fs={f.both} /> : null}
    </section>
  );
}

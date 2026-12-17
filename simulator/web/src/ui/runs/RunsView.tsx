// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Every run of this page, kept with its text and results until the page
// closes; two picked are compared side by side.

import { limitsHeld } from '../../run/results';
import type { RunRecord } from '../../run/useRun';
import { fmtClock } from '../../scenario/steps';
import { CompareView, runLabel } from './CompareView';

interface Props {
  runs: RunRecord[];
  pick: [number | null, number | null];
  setPick: (p: [number | null, number | null]) => void;
  onOpen: (r: RunRecord) => void;
  onForget: (r: RunRecord) => void;
}

function sum(r: RunRecord): string {
  const rep = r.outcome.reports[0]?.summary;
  if (!rep) return r.outcome.states.length > 0 ? 'states only' : 'no results';
  return `${rep.delivered} of ${rep.sent} delivered · ${rep.linked} of ${rep.nodes} linked · ${rep.problems} problems, ${rep.hints} hints`;
}

const STATUS: Record<RunRecord['status'], string> = {
  running: 'running',
  done: 'done',
  stopped: 'stopped',
  failed: 'failed',
};

export function RunsView({ runs, pick, setPick, onOpen, onForget }: Props) {
  const [ia, ib] = pick;
  const a = runs.find((r) => r.id === ia);
  const b = runs.find((r) => r.id === ib);
  if (runs.length === 0)
    return (
      <p className="empty">
        Every run is kept here, with its text and results, until the page closes.
      </p>
    );
  return (
    <div className="runs">
      <div className="table-wrap">
        <table className="sort-table runs-table">
          <caption className="sr-only">Runs of this page</caption>
          <thead>
            <tr>
              <th scope="col">First</th>
              <th scope="col">Second</th>
              <th scope="col">Run</th>
              <th scope="col">Simulated</th>
              <th scope="col">Results</th>
              <th scope="col">Limits</th>
              <th scope="col">
                <span className="sr-only">Actions</span>
              </th>
            </tr>
          </thead>
          <tbody>
            {runs.map((r) => {
              const held = limitsHeld(r.outcome);
              return (
                <tr key={r.id}>
                  <td>
                    <input
                      type="radio"
                      name="cmp-a"
                      checked={r.id === ia}
                      onChange={() => setPick([r.id, ib])}
                      aria-label={`${runLabel(r)} as the first`}
                    />
                  </td>
                  <td>
                    <input
                      type="radio"
                      name="cmp-b"
                      checked={r.id === ib}
                      onChange={() => setPick([ia, r.id])}
                      aria-label={`${runLabel(r)} as the second`}
                    />
                  </td>
                  <td>
                    {runLabel(r)}
                    {r.status !== 'done' ? (
                      <span className="hint"> ({STATUS[r.status]})</span>
                    ) : null}
                  </td>
                  <td className="num">{fmtClock(r.ms)}</td>
                  <td>{sum(r)}</td>
                  <td className={held === false ? 'bad' : held ? 'ok' : undefined}>
                    {held === null ? '—' : held ? 'hold' : 'do not hold'}
                  </td>
                  <td className="acts">
                    <button type="button" className="link-btn" onClick={() => onOpen(r)}>
                      Open its text
                    </button>
                    <button type="button" className="link-btn" onClick={() => onForget(r)}>
                      Forget
                    </button>
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
      {a && b && a.id !== b.id ? (
        <CompareView a={a} b={b} />
      ) : (
        <p className="hint">Pick two different runs, a first and a second, to compare them.</p>
      )}
    </div>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The run (doc/simulator/web.org, "The run"): how long the network forms
// before the measurement starts, the faults at their times, how long it is
// measured, the limits — the scenario's steps from `start` on, in order.

import { useId, useState } from 'react';
import { addLimit, LIMITS } from '../../scenario/edit-steps';
import { insert } from '../../scenario/model';
import { nodes } from '../../scenario/query';
import { fmtTime, runMs, steps } from '../../scenario/steps';
import { Field, NumberInput } from '../controls';
import type { ScenarioState } from '../useScenario';
import { FaultForm } from './FaultForm';
import { StepRow } from './StepRow';

function LimitForm({ s }: { s: ScenarioState }) {
  const [what, setWhat] = useState('delivered_pm');
  const [op, setOp] = useState('>=');
  const [n, setN] = useState(990);
  const opId = useId();
  return (
    <form
      className="limit-form"
      onSubmit={(e) => {
        e.preventDefault();
        s.edit((sc) => addLimit(sc, what, op, n));
      }}
    >
      <Field label="A limit on">
        {(id) => (
          <select id={id} value={what} onChange={(e) => setWhat(e.target.value)}>
            {LIMITS.map((l) => (
              <option key={l.what} value={l.what}>
                {l.label}
              </option>
            ))}
          </select>
        )}
      </Field>
      <div className="row2">
        <div className="field">
          <label htmlFor={opId}>must be</label>
          <select id={opId} value={op} onChange={(e) => setOp(e.target.value)}>
            <option value=">=">at least</option>
            <option value="<=">at most</option>
            <option value="==">exactly</option>
          </select>
        </div>
        <Field label="this">
          {(id) => <NumberInput id={id} value={n} step={1} onCommit={(v) => setN(Math.round(v))} />}
        </Field>
      </div>
      <button type="submit">Add the limit</button>
    </form>
  );
}

/** start, ten minutes to form, mark, half an hour measured, report. */
const SKELETON = [
  { k: 'start' as const },
  { k: 'run' as const, ms: '600000' },
  { k: 'mark' as const },
  { k: 'run' as const, ms: '1800000' },
  { k: 'report' as const },
];

export function StepsPanel({ s, channels }: { s: ScenarioState; channels: number[] }) {
  const { list, end } = steps(s.sc);
  const started = list.some((st) => st.c.k === 'start');
  const forming = list.filter((st) => st.phase === 'forming').reduce((a, st) => a + runMs(st.c), 0);
  const measured = list
    .filter((st) => st.phase === 'measured')
    .reduce((a, st) => a + runMs(st.c), 0);
  const mark = list.find((st) => st.c.k === 'mark');
  const offer = Math.min(end, (mark?.t ?? 0) + 300_000);
  const hasReport = list.some((st) => st.c.k === 'report');
  return (
    <div className="panel-body">
      {started ? (
        <p className="run-sum">
          {forming > 0 ? `The network forms for ${fmtTime(forming)}, ` : ''}
          {measured > 0 ? `${fmtTime(measured)} are measured; ` : ''}
          {fmtTime(end)} in all.
        </p>
      ) : (
        <div className="note">
          <p>
            No <code>start</code>: the nodes are never switched on.
          </p>
          <button
            type="button"
            onClick={() => s.edit((sc) => insert(sc, sc.lines.length, SKELETON))}
          >
            Add a run: 10 min to form, 30 min measured
          </button>
        </div>
      )}
      <ol className="steps">
        {list.map((st) => (
          <StepRow key={st.i} st={st} s={s} />
        ))}
      </ol>
      {started && !hasReport ? (
        <p className="note">
          No results yet: add “Results of the measurement” below, or a limit (it brings them).
        </p>
      ) : null}
      {started ? (
        <>
          <h3>A fault, or a step, at a time</h3>
          <FaultForm s={s} nodes={nodes(s.sc)} at={offer} channels={channels} />
          <h3>A limit</h3>
          <p className="hint">
            Checked after the last results; the run fails when one does not hold.
          </p>
          <LimitForm s={s} />
        </>
      ) : null}
    </div>
  );
}

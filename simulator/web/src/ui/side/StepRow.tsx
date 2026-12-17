// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// One step of the run, in plain words, at its time: a run's length can be
// changed, a fault or a limit removed. Lines the page does not edit (a
// `send`, a `gpio`) are shown as they are; the text view edits them.

import type { ReactNode } from 'react';
import { removeLine } from '../../scenario/edit-setup';
import { limitLabel, setLimit, setRun } from '../../scenario/edit-steps';
import { fmtClock, fmtTime, runMs, type Step } from '../../scenario/steps';
import { NumberInput } from '../controls';
import type { ScenarioState } from '../useScenario';

const OPS = ['>=', '<=', '=='];

function words(st: Step): string {
  const c = st.c;
  switch (c.k) {
    case 'start':
      return 'Every node is switched on';
    case 'mark':
      return 'The measurement starts';
    case 'report':
      return 'Results of the measurement';
    case 'state':
      return 'The state of every node';
    case 'off':
      return `${c.name} is switched off`;
    case 'on':
      return `${c.name} is switched on`;
    case 'move':
      return `${c.name} moves to ${c.x}, ${c.y} m`;
    case 'sleepy':
      return c.on === 'on' ? `${c.name} goes to sleep` : `${c.name} wakes up for good`;
    case 'jam':
      return `Channel ${c.ch} jammed at ${c.dbm} dBm`;
    case 'unjam':
      return 'Every channel free again';
    case 'node':
      return `${c.name} is added at ${c.x}, ${c.y} m`;
    default:
      return '';
  }
}

const REMOVABLE = new Set([
  'mark',
  'report',
  'state',
  'off',
  'on',
  'move',
  'sleepy',
  'jam',
  'unjam',
  'expect',
]);

export function StepRow({ st, s }: { st: Step; s: ScenarioState }) {
  const c = st.c;
  const rm = REMOVABLE.has(c.k) ? (
    <button
      type="button"
      className="icon"
      aria-label={`Remove: ${s.sc.lines[st.i]?.text}`}
      onClick={() => s.edit((sc) => removeLine(sc, st.i))}
    >
      ×
    </button>
  ) : null;
  let body: ReactNode;
  if (c.k === 'run') {
    const ms = runMs(c);
    body = (
      <>
        <span>Runs for</span>
        <NumberInput
          id={`run-${st.i}`}
          label="Seconds"
          value={ms / 1000}
          min={0}
          step={10}
          onCommit={(v) => s.edit((sc) => setRun(sc, st.i, v * 1000))}
        />
        <span>s</span>
        <span className="hint">
          {fmtTime(ms)}
          {st.phase === 'forming'
            ? ': the network forms'
            : st.phase === 'measured'
              ? ': measured'
              : ''}
        </span>
      </>
    );
  } else if (c.k === 'expect') {
    body = (
      <>
        <span>Limit: {limitLabel(c.what)}</span>
        <select
          aria-label="Comparison"
          value={c.op}
          onChange={(e) =>
            s.edit((sc) => setLimit(sc, st.i, c.what, e.target.value, Number(c.limit)))
          }
        >
          {OPS.map((o) => (
            <option key={o} value={o}>
              {o === '>=' ? 'at least' : o === '<=' ? 'at most' : 'exactly'}
            </option>
          ))}
        </select>
        <NumberInput
          id={`lim-${st.i}`}
          label="Limit"
          value={Number(c.limit)}
          step={1}
          onCommit={(v) => s.edit((sc) => setLimit(sc, st.i, c.what, c.op, v))}
        />
      </>
    );
  } else {
    const w = words(st);
    body = w ? <span>{w}</span> : <code className="raw">{s.sc.lines[st.i]?.text.trim()}</code>;
  }
  return (
    <li className={`step k-${c.k}${st.phase ? ` p-${st.phase}` : ''}`}>
      <span className="clock">{fmtClock(st.t)}</span>
      <span className="what">{body}</span>
      {rm}
    </li>
  );
}

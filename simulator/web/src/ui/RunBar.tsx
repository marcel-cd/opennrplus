// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Run and stop, how far the run is in simulated time, and how it ended:
// in how long, the lines the engine refused, whether the limits held.

import { limitsHeld } from '../run/results';
import type { RunRecord } from '../run/useRun';
import { fmtClock } from '../scenario/steps';
import { download } from './files';
import { plural } from './format';

interface Props {
  run: RunRecord | null;
  stale: boolean; // the text changed since that run
  onRun: () => void;
  onStop: () => void;
  onShowErrors: () => void;
}

function status(r: RunRecord): string {
  const sim = fmtClock(r.ms);
  switch (r.status) {
    case 'running':
      return `Running: ${sim} of ${fmtClock(r.totalMs)} simulated`;
    case 'done':
      return `Done: ${fmtClock(r.ms)} simulated in ${(r.wallMs / 1000).toFixed(1)} s, ${plural(r.outcome.events, 'event')}`;
    case 'stopped':
      return `Stopped at ${sim} of ${fmtClock(r.totalMs)}`;
    default:
      return `The engine did not run: ${r.failure ?? 'unknown'}`;
  }
}

export function RunBar({ run, stale, onRun, onStop, onShowErrors }: Props) {
  const running = run?.status === 'running';
  const errs = run?.outcome.errs.length ?? 0;
  const held = run ? limitsHeld(run.outcome) : null;
  return (
    <section className="run-bar" aria-label="Run">
      {running ? (
        <button type="button" className="primary stop" onClick={onStop} title="Stop the run (Esc)">
          Stop
        </button>
      ) : (
        <button
          type="button"
          className="primary"
          onClick={onRun}
          title="Run the scenario (Ctrl+Enter)"
        >
          Run
        </button>
      )}
      <div className="run-state">
        {run ? (
          <>
            <progress value={run.ms} max={Math.max(1, run.totalMs)} aria-label="Simulated time" />
            <span role="status">{status(run)}</span>
          </>
        ) : (
          <span className="hint">
            Runs the scenario as the command line does, with the settings file under it, in your
            browser.
          </span>
        )}
      </div>
      <div className="run-flags">
        {run && stale && !running ? (
          <span className="flag">The text changed since this run</span>
        ) : null}
        {errs > 0 ? (
          <button type="button" className="flag bad" onClick={onShowErrors}>
            The engine refused {plural(errs, 'line')}
          </button>
        ) : null}
        {held === false && !running ? (
          <span className="flag bad">A limit does not hold</span>
        ) : null}
        {held === true && !running ? <span className="flag ok">Every limit holds</span> : null}
        {run && !running && run.events.length > 0 ? (
          <button
            type="button"
            className="link-btn"
            onClick={() =>
              download(`${run.name}-events.jsonl`, run.events.join(''), 'application/x-ndjson')
            }
          >
            Events (.jsonl)
          </button>
        ) : null}
      </div>
    </section>
  );
}

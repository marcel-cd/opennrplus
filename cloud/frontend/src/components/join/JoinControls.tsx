// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type ReactNode, useState } from 'react';
import { DEFAULT_OPEN_S, type useJoining } from '../../hooks/useJoining.js';

/** Seconds; 0 stands for "until closed" in the choice. */
const FOR = [
  { s: 300, l: '5 min' },
  { s: 900, l: '15 min' },
  { s: 1800, l: '30 min' },
  { s: 3600, l: '1 hour' },
  { s: 0, l: 'until closed' },
];

/**
 * Open joining for a time, or close it. Open shows where it can still be
 * opened by the operator (again, when the gateway did not confirm), Close
 * where the operator's window is open or opening (the gateway's button
 * window closes by itself).
 */
export function JoinControls({
  join,
  where,
}: {
  join: ReturnType<typeof useJoining>;
  where?: ReactNode;
}) {
  const [secs, setSecs] = useState(DEFAULT_OPEN_S);
  if (join.at.length === 0) return null;
  return (
    <div className="form-row">
      {where}
      {join.canOpen && (
        <>
          <label className="lbl">
            <span>For</span>
            <select
              className="field"
              value={secs}
              onChange={(e) => setSecs(Number(e.target.value))}
            >
              {FOR.map((f) => (
                <option key={f.s} value={f.s}>
                  {f.l}
                </option>
              ))}
            </select>
          </label>
          <button
            type="button"
            className="btn primary"
            disabled={join.busy}
            onClick={() => join.openFor(secs || null)}
          >
            Open joining
          </button>
        </>
      )}
      {join.closable && (
        <button type="button" className="btn" disabled={join.busy} onClick={join.close}>
          Close
        </button>
      )}
      {join.error && <span className="error-text">{join.error}</span>}
    </div>
  );
}

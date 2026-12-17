// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type Setting, settingName, settingProblem } from '@opennrplus/shared';
import type { KeyText } from '../../lib/keys.js';

/**
 * One setting: its plain name and what it does, the settings file's value
 * and the safe range, the value in use, and a field for a new one. `set`:
 * the operator set it (the file's otherwise); `draft`: not applied yet.
 */
export function SettingRow({
  k,
  text,
  current,
  set,
  draft,
  onDraft,
  onReset,
}: {
  k: Setting;
  text: KeyText;
  current: number;
  set: boolean;
  draft: number | null | undefined;
  onDraft: (v: number | undefined) => void;
  onReset: () => void;
}) {
  const shown = draft === undefined ? current : draft === null ? k.initial : draft;
  const problem = draft != null ? settingProblem(k, draft) : null;
  const name = settingName(k.ref);
  const id = `setting-${name.replace(/[^a-z0-9_]+/g, '-')}`;
  const range = k.allowed.length ? `one of ${k.allowed.join(', ')}` : `${k.min} to ${k.max}`;
  return (
    <div className={`setting${draft !== undefined ? ' changed' : ''}`}>
      <div className="what">
        <label htmlFor={id} style={{ fontWeight: 600 }}>
          {text.label} {draft !== undefined && <span className="tag changed">not applied</span>}
          {draft === undefined && set && <span className="tag changed">set here</span>}
        </label>
        {text.help && <span className="hint">{text.help}</span>}
        <span className="hint">
          {range}; the settings file says {k.initial}. <span className="mono">{name}</span>
        </span>
        {problem && <span className="error-text">{problem}</span>}
      </div>
      <div className="ctl">
        {k.allowed.length ? (
          <select
            id={id}
            className="field"
            value={shown}
            onChange={(e) => onDraft(change(Number(e.target.value), current))}
          >
            {k.allowed.map((v) => (
              <option key={v} value={v}>
                {v}
              </option>
            ))}
          </select>
        ) : (
          <input
            id={id}
            className="field"
            type="number"
            min={k.min}
            max={k.max}
            value={shown}
            style={{ width: 110 }}
            onChange={(e) =>
              onDraft(e.target.value === '' ? undefined : change(Number(e.target.value), current))
            }
          />
        )}
        {text.unit && <span className="hint">{text.unit}</span>}
        {(set || draft !== undefined) && (
          <button
            type="button"
            className="btn small"
            onClick={onReset}
            title="Back to the settings file's value"
          >
            Reset
          </button>
        )}
      </div>
    </div>
  );
}

/** A value equal to the one in use is no change. */
function change(v: number, current: number): number | undefined {
  return v === current ? undefined : v;
}

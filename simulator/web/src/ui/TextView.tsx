// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The whole text, editable: the scenario as the command line runs it. A
// line the engine refused in the last run is marked at its number, with
// the engine's words (its `err` event) below.

import { useRef, useState } from 'react';
import type { LineErr } from '../run/results';
import { SETTINGS_FILE } from '../scenario/settings';

const LH = 20; // px per line: the gutter, the marks and the text keep to it

interface Props {
  text: string;
  name: string;
  onChange: (text: string) => void;
  errs: LineErr[]; // of the last run of this very text
  stale: boolean; // the last run was of another text
}

export function TextView({ text, name, onChange, errs, stale }: Props) {
  const area = useRef<HTMLTextAreaElement>(null);
  const [top, setTop] = useState(0);
  const lines = text.split('\n');
  const bad = new Map<number, string>();
  for (const e of errs) if (!e.settings && !bad.has(e.line)) bad.set(e.line, e.s);

  const goTo = (line: number) => {
    const el = area.current;
    if (!el) return;
    const start = lines.slice(0, line).reduce((n, l) => n + l.length + 1, 0);
    el.focus();
    el.setSelectionRange(start, start + (lines[line]?.length ?? 0));
    el.scrollTop = Math.max(0, line * LH - el.clientHeight / 3);
  };

  return (
    <div className="text-view">
      <p className="hint">
        The scenario as the command line runs it:{' '}
        <code>
          onrp-sim ../../firmware/conf/{SETTINGS_FILE.name} {name}.sim
        </code>{' '}
        in simulator/engine. One command per line; # starts a comment.
      </p>
      <div className="editor">
        <div className="gutter" aria-hidden="true">
          <div className="gutter-in" style={{ transform: `translateY(${-top}px)` }}>
            {lines.map((_, i) => (
              // biome-ignore lint/suspicious/noArrayIndexKey: a line's number is its key
              <div key={i} className={bad.has(i) ? 'err' : undefined} title={bad.get(i)}>
                {i + 1}
              </div>
            ))}
          </div>
        </div>
        <div className="marks" aria-hidden="true">
          {[...bad.keys()].map((i) => (
            <div key={i} className="mark-line" style={{ top: `${i * LH - top + 8}px` }} />
          ))}
        </div>
        <textarea
          ref={area}
          value={text}
          wrap="off"
          spellCheck={false}
          aria-label="The scenario's text"
          onChange={(e) => onChange(e.target.value)}
          onScroll={(e) => setTop(e.currentTarget.scrollTop)}
        />
      </div>
      {stale && errs.length > 0 ? (
        <p className="hint">The text changed since the last run: run it again to check it.</p>
      ) : null}
      {!stale && errs.length > 0 ? (
        <ul className="errs" aria-label="Lines the engine refused">
          {errs.map((e, k) => (
            // biome-ignore lint/suspicious/noArrayIndexKey: errors keep their order
            <li key={k}>
              {e.settings ? (
                <span>
                  {SETTINGS_FILE.name}, line {e.line + 1}:
                </span>
              ) : (
                <button type="button" className="link-btn" onClick={() => goTo(e.line)}>
                  Line {e.line + 1}:
                </button>
              )}{' '}
              <span>{e.s}</span>
            </li>
          ))}
        </ul>
      ) : null}
    </div>
  );
}

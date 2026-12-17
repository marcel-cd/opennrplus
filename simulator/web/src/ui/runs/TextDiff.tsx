// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// How two runs' texts differ: the lines removed and added, with two lines
// around each change.

import { diffLines } from '../../run/diff';

const AROUND = 2;

export function TextDiff({ a, b }: { a: string; b: string }) {
  const d = diffLines(a, b);
  if (d.every((l) => l.k === 'same')) return <p className="hint">The same text.</p>;
  const near = d.map((_, i) =>
    d.slice(Math.max(0, i - AROUND), i + AROUND + 1).some((l) => l.k !== 'same'),
  );
  return (
    <pre className="diff">
      {d.map((l, i) => {
        if (!near[i])
          return near[i - 1] ? (
            <span key={`gap-${l.a}-${l.b}`} className="gap">
              ⋯{'\n'}
            </span>
          ) : null;
        const sign = l.k === 'add' ? '+' : l.k === 'del' ? '−' : ' ';
        return (
          <span key={`${l.k}-${l.a}-${l.b}`} className={l.k}>
            {sign} {l.text}
            {'\n'}
          </span>
        );
      })}
    </pre>
  );
}

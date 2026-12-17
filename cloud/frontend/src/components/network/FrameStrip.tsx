// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { SUBSLOTS } from '../../lib/airtime.js';

export interface Seg {
  from: number;
  len: number;
  cls: string;
  label?: string;
}

/** One 10 ms frame, 48 subslots; what is not named is free. */
export function FrameStrip({ segs, label }: { segs: Seg[]; label: string }) {
  const parts: Seg[] = [];
  let at = 0;
  for (const s of [...segs].sort((a, b) => a.from - b.from)) {
    if (s.from > at) parts.push({ from: at, len: s.from - at, cls: 's-free' });
    parts.push(s);
    at = s.from + s.len;
  }
  if (at < SUBSLOTS) parts.push({ from: at, len: SUBSLOTS - at, cls: 's-free', label: 'free' });
  return (
    <div>
      <div className="strip" role="img" aria-label={label}>
        {parts.map((p) => (
          <span
            key={p.from}
            className={p.cls}
            style={{ flex: p.len }}
            title={`subslots ${p.from}–${p.from + p.len - 1}`}
          >
            {p.label ?? ''}
          </span>
        ))}
      </div>
      <div className="ruler">
        {[0, 8, 16, 24, 32, 40, 47].map((n) => (
          <span key={n}>{n}</span>
        ))}
      </div>
    </div>
  );
}

export function FrameLegend() {
  return (
    <div className="legend hint">
      <span>
        <i className="s-bcn" />
        beacon
      </span>
      <span>
        <i className="s-ra" />
        random access window
      </span>
      <span>
        <i className="s-ans" />
        answers to random access
      </span>
      <span>
        <i className="s-ul" />a node sends
      </span>
      <span>
        <i className="s-dl" />
        the gateway sends
      </span>
    </div>
  );
}

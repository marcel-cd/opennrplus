// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The grid in metres: a line every step, every fifth stronger and named.

import { gridStep, type Size, toScreen, toWorld, type View } from './geometry';

function lines(from: number, to: number, step: number): number[] {
  const out: number[] = [];
  for (let k = Math.ceil(from / step); k * step <= to && out.length < 400; k++) out.push(k);
  return out;
}

const label = (m: number) => `${Number(m.toFixed(1))} m`;

export function Grid({ view, size }: { view: View; size: Size }) {
  const step = gridStep(view.scale);
  const a = toWorld(view, size, 0, 0);
  const b = toWorld(view, size, size.w, size.h);
  const xs = lines(a.x, b.x, step);
  const ys = lines(a.y, b.y, step);
  return (
    <g className="grid">
      {xs.map((k) => {
        const x = toScreen(view, size, k * step, 0).x;
        const major = k % 5 === 0;
        return (
          <g key={`x${k}`}>
            <line x1={x} x2={x} y1={0} y2={size.h} className={major ? 'major' : undefined} />
            {major ? (
              <text x={x + 3} y={12}>
                {label(k * step)}
              </text>
            ) : null}
          </g>
        );
      })}
      {ys.map((k) => {
        const y = toScreen(view, size, 0, k * step).y;
        const major = k % 5 === 0;
        return (
          <g key={`y${k}`}>
            <line x1={0} x2={size.w} y1={y} y2={y} className={major ? 'major' : undefined} />
            {major && k !== 0 ? (
              <text x={3} y={y - 3}>
                {label(k * step)}
              </text>
            ) : null}
          </g>
        );
      })}
      <text className="step" x={size.w - 8} y={size.h - 8} textAnchor="end">
        grid {label(step)}
      </text>
    </g>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Each node's link to its parent, an arrow towards the parent, coloured by
// its margin: green with room to spare, amber, red at the edge of reach.

import { marginClass } from '../../run/events';
import { R } from './Glyph';
import type { MapNode } from './types';

type At = (n: MapNode) => { x: number; y: number };

export function LinkMarkers() {
  return (
    <defs>
      {(['good', 'fair', 'weak'] as const).map((m) => (
        <marker
          key={m}
          id={`arrow-${m}`}
          className={`arrow m-${m}`}
          viewBox="0 0 10 10"
          refX="9"
          refY="5"
          markerWidth="7"
          markerHeight="7"
          orient="auto-start-reverse"
        >
          <path d="M0 0L10 5L0 10z" />
        </marker>
      ))}
    </defs>
  );
}

export function Links({ nodes, at }: { nodes: MapNode[]; at: At }) {
  const byName = new Map(nodes.map((n) => [n.name, n]));
  return (
    <g className="links">
      {nodes.map((n) => {
        const r = n.run;
        const p = r?.on && r.linked ? byName.get(r.parent) : undefined;
        if (!r || !p) return null;
        const a = at(n);
        const b = at(p);
        const d = Math.hypot(b.x - a.x, b.y - a.y);
        if (d < 2 * R + 6) return null;
        const ux = (b.x - a.x) / d;
        const uy = (b.y - a.y) / d;
        const m = marginClass(r.rssi);
        return (
          <line
            key={n.name}
            className={`link m-${m}`}
            x1={a.x + ux * (R + 2)}
            y1={a.y + uy * (R + 2)}
            x2={b.x - ux * (R + 5)}
            y2={b.y - uy * (R + 5)}
            markerEnd={`url(#arrow-${m})`}
          />
        );
      })}
    </g>
  );
}

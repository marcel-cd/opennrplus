// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// One node on the map: the gateway a square, a node a circle — filled when
// it may route, hollow and dashed when it sleeps; during a run a router
// ringed, a node without a link red, one switched off grey.

import type { KeyboardEvent } from 'react';
import { marginDb } from '../../run/events';
import type { MapNode } from './types';

export const R = 7;

function describe(n: MapNode): string {
  const what = n.sink
    ? 'the gateway'
    : n.sleepy
      ? 'a sleeping node'
      : n.mayRoute
        ? 'a node that may route'
        : 'a node with a slot only';
  const r = n.run;
  if (!r || n.sink) return `${n.name}: ${what}`;
  if (!r.on) return `${n.name}: ${what}, switched off`;
  if (!r.linked) return `${n.name}: ${what}, without a link`;
  return `${n.name}: ${what}${r.router ? ', routes' : ''}; parent ${r.parent}, ${r.rssi} dBm (${marginDb(r.rssi)} dB above the noise)`;
}

export function classOf(n: MapNode, selected: boolean): string {
  const c = ['node-glyph'];
  if (n.sink) c.push('sink');
  else if (n.sleepy) c.push('sleepy');
  else if (!n.mayRoute) c.push('slot');
  if (n.run && !n.sink) {
    if (!n.run.on) c.push('off');
    else if (!n.run.linked) c.push('unlinked');
    else if (n.run.router) c.push('router');
  }
  if (n.later) c.push('later');
  if (selected) c.push('selected');
  return c.join(' ');
}

interface Props {
  n: MapNode;
  x: number;
  y: number;
  selected: boolean;
  onSelect: (name: string) => void;
}

export function Glyph({ n, x, y, selected, onSelect }: Props) {
  const key = (e: KeyboardEvent<SVGGElement>) => {
    if (e.key === 'Enter' || e.key === ' ') {
      e.preventDefault();
      e.stopPropagation();
      onSelect(n.name);
    }
  };
  return (
    // biome-ignore lint/a11y/useSemanticElements: an SVG shape cannot be a <button>
    <g
      className={classOf(n, selected)}
      data-node={n.name}
      transform={`translate(${x} ${y})`}
      role="button"
      tabIndex={0}
      aria-label={describe(n)}
      aria-pressed={selected}
      onKeyDown={key}
    >
      <title>{describe(n)}</title>
      {selected ? <circle className="halo" r={R + 7} /> : null}
      {n.run?.router && n.run.on ? <circle className="router-ring" r={R + 4} /> : null}
      {n.sink ? (
        <rect className="shape" x={-R - 1} y={-R - 1} width={2 * R + 2} height={2 * R + 2} rx={3} />
      ) : (
        <circle className="shape" r={R} />
      )}
      {n.run && !n.run.on && !n.sink ? <path className="cross" d="M-4 -4L4 4M4 -4L-4 4" /> : null}
      <text className="node-label" x={R + 5} y={4}>
        {n.name}
      </text>
    </g>
  );
}

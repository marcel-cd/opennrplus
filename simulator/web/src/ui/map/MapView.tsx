// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The map (doc/simulator/web.org, "The map"): the world in metres with a
// grid, zoom (wheel, + and -) and pan (drag the ground, arrow keys). A
// click on the ground adds a node of the chosen kind, a drag moves one, a
// click selects one; Delete removes the selected one, arrows move it.

import { type KeyboardEvent, type PointerEvent, useEffect, useRef, useState } from 'react';
import { Glyph } from './Glyph';
import { Grid } from './Grid';
import { fitView, type Size, snap, toScreen, toWorld, type View, zoomAt } from './geometry';
import { LinkMarkers, Links } from './Links';
import type { MapNode } from './types';

interface Props {
  nodes: MapNode[];
  selected: string | null;
  adding: string | null; // the kind a click adds, null: clicks select
  fitKey: string; // a new scenario: the view fits it
  onSelect: (name: string | null) => void;
  onAdd: (x: number, y: number) => void;
  onMove: (name: string, x: number, y: number) => void;
  onRemove: (name: string) => void;
  onStopAdding: () => void;
}

interface Drag {
  id: number;
  node: string | null; // null: the ground
  px: number;
  py: number;
  moved: boolean;
  view: View;
}

export function MapView(p: Props) {
  const box = useRef<HTMLDivElement>(null);
  const svg = useRef<SVGSVGElement>(null);
  const [measured, setMeasured] = useState<Size | null>(null);
  const size = measured ?? { w: 800, h: 520 };
  const [view, setView] = useState<View | null>(null);
  const [drag, setDrag] = useState<Drag | null>(null);
  const [ghost, setGhost] = useState<{ name: string; x: number; y: number } | null>(null);
  const nodesRef = useRef(p.nodes);
  nodesRef.current = p.nodes;

  useEffect(() => {
    const el = box.current;
    if (!el) return;
    const ro = new ResizeObserver(([e]) => {
      if (e)
        setMeasured({
          w: Math.max(200, e.contentRect.width),
          h: Math.max(200, e.contentRect.height),
        });
    });
    ro.observe(el);
    return () => ro.disconnect();
  }, []);

  // A new scenario, or the map's size first known: the view fits it.
  // biome-ignore lint/correctness/useExhaustiveDependencies: fits on fitKey, not on every edit
  useEffect(() => setView(fitView(nodesRef.current, size)), [p.fitKey, measured !== null]);

  const v = view ?? fitView(p.nodes, size);
  const viewRef = useRef(v);
  viewRef.current = v;
  const sizeRef = useRef(size);
  sizeRef.current = size;

  // The wheel zooms: a listener that may stop the page from scrolling.
  useEffect(() => {
    const el = svg.current;
    if (!el) return;
    const wheel = (e: WheelEvent) => {
      e.preventDefault();
      const r = el.getBoundingClientRect();
      const f = Math.exp(-e.deltaY * (e.deltaMode === 1 ? 0.05 : 0.0015));
      setView(zoomAt(viewRef.current, sizeRef.current, f, e.clientX - r.left, e.clientY - r.top));
    };
    el.addEventListener('wheel', wheel, { passive: false });
    return () => el.removeEventListener('wheel', wheel);
  }, []);

  const local = (e: PointerEvent) => {
    const r = svg.current!.getBoundingClientRect();
    return { px: e.clientX - r.left, py: e.clientY - r.top };
  };

  const down = (e: PointerEvent<SVGSVGElement>) => {
    if (e.button !== 0) return;
    const hit = (e.target as Element).closest('[data-node]');
    const { px, py } = local(e);
    svg.current?.setPointerCapture(e.pointerId);
    setDrag({
      id: e.pointerId,
      node: hit?.getAttribute('data-node') ?? null,
      px,
      py,
      moved: false,
      view: v,
    });
  };

  const move = (e: PointerEvent<SVGSVGElement>) => {
    if (!drag || drag.id !== e.pointerId) return;
    const { px, py } = local(e);
    const moved = drag.moved || Math.hypot(px - drag.px, py - drag.py) > 3;
    if (moved && !drag.moved) setDrag({ ...drag, moved });
    if (!moved) return;
    if (drag.node === null) {
      const d = drag.view;
      setView({ ...d, cx: d.cx - (px - drag.px) / d.scale, cy: d.cy - (py - drag.py) / d.scale });
    } else {
      const w = toWorld(v, size, px, py);
      setGhost({ name: drag.node, x: snap(w.x, e.shiftKey), y: snap(w.y, e.shiftKey) });
    }
  };

  const up = (e: PointerEvent<SVGSVGElement>) => {
    if (!drag || drag.id !== e.pointerId) return;
    setDrag(null);
    setGhost(null);
    if (drag.node !== null) {
      if (drag.moved && ghost) p.onMove(ghost.name, ghost.x, ghost.y);
      else if (!drag.moved) p.onSelect(drag.node);
      return;
    }
    if (drag.moved) return;
    if (p.adding !== null) {
      const w = toWorld(v, size, drag.px, drag.py);
      p.onAdd(snap(w.x, e.shiftKey), snap(w.y, e.shiftKey));
    } else p.onSelect(null);
  };

  const key = (e: KeyboardEvent<SVGSVGElement>) => {
    const sel = p.nodes.find((n) => n.name === p.selected);
    const arrows: Record<string, [number, number]> = {
      ArrowLeft: [-1, 0],
      ArrowRight: [1, 0],
      ArrowUp: [0, -1],
      ArrowDown: [0, 1],
    };
    const a = arrows[e.key];
    if (a && sel) {
      const m = e.shiftKey ? 10 : 1;
      p.onMove(sel.name, sel.x + a[0] * m, sel.y + a[1] * m);
    } else if (a) {
      setView({ ...v, cx: v.cx + (a[0] * 60) / v.scale, cy: v.cy + (a[1] * 60) / v.scale });
    } else if ((e.key === 'Delete' || e.key === 'Backspace') && sel) {
      p.onRemove(sel.name);
    } else if (e.key === '+' || e.key === '=')
      setView(zoomAt(v, size, 1.25, size.w / 2, size.h / 2));
    else if (e.key === '-') setView(zoomAt(v, size, 0.8, size.w / 2, size.h / 2));
    else if (e.key === 'f') setView(fitView(p.nodes, size));
    else if (e.key === 'Escape') {
      p.onSelect(null);
      p.onStopAdding();
    } else return;
    e.preventDefault();
  };

  const shown = p.nodes.map((n) => (ghost?.name === n.name ? { ...n, x: ghost.x, y: ghost.y } : n));
  const at = (n: MapNode) => toScreen(v, size, n.x, n.y);

  return (
    <div className="map-box" ref={box}>
      <div className="map-zoom">
        <button
          type="button"
          onClick={() => setView(zoomAt(v, size, 1.25, size.w / 2, size.h / 2))}
          aria-label="Zoom in"
        >
          +
        </button>
        <button
          type="button"
          onClick={() => setView(zoomAt(v, size, 0.8, size.w / 2, size.h / 2))}
          aria-label="Zoom out"
        >
          −
        </button>
        <button
          type="button"
          onClick={() => setView(fitView(p.nodes, size))}
          title="Show every node (F)"
        >
          Fit
        </button>
      </div>
      <svg
        ref={svg}
        className={`map${p.adding !== null ? ' adding' : ''}${drag?.moved && drag.node === null ? ' panning' : ''}`}
        width={size.w}
        height={size.h}
        role="application"
        aria-label="Map of the network, in metres. Click the ground to add a node; drag a node to move it; Delete removes the selected node, arrow keys move it or the map, + and - zoom, F fits."
        // biome-ignore lint/a11y/noNoninteractiveTabindex: the map is a widget of its own (role application) that takes keys
        tabIndex={0}
        onKeyDown={key}
        onPointerDown={down}
        onPointerMove={move}
        onPointerUp={up}
        onPointerCancel={() => {
          setDrag(null);
          setGhost(null);
        }}
      >
        <LinkMarkers />
        <Grid view={v} size={size} />
        <Links nodes={shown} at={at} />
        {shown.map((n) => {
          const s = at(n);
          return (
            <Glyph
              key={n.name}
              n={n}
              x={s.x}
              y={s.y}
              selected={n.name === p.selected}
              onSelect={p.onSelect}
            />
          );
        })}
      </svg>
    </div>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The map's view of the world: metres to pixels and back. x grows to the
// right, y downwards, as the scenarios place their nodes.

export interface View {
  cx: number; // the metres at the middle of the map
  cy: number;
  scale: number; // pixels per metre
}

export interface Size {
  w: number;
  h: number;
}

export const SCALE_MIN = 0.2;
export const SCALE_MAX = 200;

export const toScreen = (v: View, s: Size, x: number, y: number) => ({
  x: (x - v.cx) * v.scale + s.w / 2,
  y: (y - v.cy) * v.scale + s.h / 2,
});

export const toWorld = (v: View, s: Size, px: number, py: number) => ({
  x: (px - s.w / 2) / v.scale + v.cx,
  y: (py - s.h / 2) / v.scale + v.cy,
});

/** The view that shows every point, with room around them. */
export function fitView(points: { x: number; y: number }[], s: Size): View {
  const xs = points.length > 0 ? points.map((p) => p.x) : [0, 100];
  const ys = points.length > 0 ? points.map((p) => p.y) : [0, 60];
  const [x0, x1, y0, y1] = [Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)];
  // At least a hall's size: room to add nodes around a lone gateway.
  const w = Math.max(x1 - x0, 60);
  const h = Math.max(y1 - y0, 30);
  const scale = Math.min((s.w - 120) / w, (s.h - 90) / h);
  return {
    cx: (x0 + x1) / 2,
    cy: (y0 + y1) / 2,
    scale: Math.min(SCALE_MAX, Math.max(SCALE_MIN, scale)),
  };
}

/** Zoomed by f, the point under (px, py) staying where it is. */
export function zoomAt(v: View, s: Size, f: number, px: number, py: number): View {
  const scale = Math.min(SCALE_MAX, Math.max(SCALE_MIN, v.scale * f));
  const p = toWorld(v, s, px, py);
  return { scale, cx: p.x - (px - s.w / 2) / scale, cy: p.y - (py - s.h / 2) / scale };
}

const STEPS = [0.5, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000];

/** The grid's spacing in metres: lines at least 40 pixels apart. */
export const gridStep = (scale: number) => STEPS.find((m) => m * scale >= 40) ?? 5000;

/** Metres where a dragged node lands: whole metres, a tenth with Shift. */
export const snap = (v: number, fine: boolean) => (fine ? Math.round(v * 10) / 10 : Math.round(v));

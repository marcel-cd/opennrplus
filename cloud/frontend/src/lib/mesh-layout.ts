// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type HierarchyNode, hierarchy, tree } from 'd3-hierarchy';
import type { MeshGraph, MeshVertex } from './mesh-graph.js';

/** A card's size and the spacing of the drawing, in flow units (px at zoom 1). */
export const CARD_W = 190;
export const CARD_H = 92;
const COL = CARD_W + 34;
const ROW = CARD_H + 112;
const TREE_GAP = 72;
export const CELL_PAD = 14;
/** A cell's label: above a gateway's cards, below a router's (its link comes in at the top). */
export const CELL_HEAD = 24;

export interface Box {
  x: number;
  y: number;
  w: number;
  h: number;
}

export interface MeshLayout {
  /** Each vertex's card, its top left corner. */
  pos: Map<string, { x: number; y: number }>;
  /** Each cell's box, by its FT's vertex. */
  cells: Map<string, Box>;
  /** The drawing's size. */
  size: { w: number; h: number };
}

/**
 * A tidy tree per gateway (d3-hierarchy, Reingold–Tilford), top down, the
 * trees side by side. Neighbours sit apart by the leaves below them, so a
 * cell's box (an FT and its children) never covers a card of another.
 */
export function layoutMesh(g: MeshGraph): MeshLayout {
  const kids = new Map<string, MeshVertex[]>();
  for (const v of g.vertices) {
    if (v.parentId) kids.set(v.parentId, [...(kids.get(v.parentId) ?? []), v]);
  }
  const pos = new Map<string, { x: number; y: number }>();
  const cells = new Map<string, Box>();
  let left = 0;
  for (const root of g.vertices.filter((v) => v.parentId == null)) {
    const h = hierarchy(root, (v) => kids.get(v.id)).count();
    const span = (n: HierarchyNode<MeshVertex>) => n.value ?? 1;
    const t = tree<MeshVertex>()
      .nodeSize([COL, ROW])
      .separation((a, b) => (span(a) + span(b)) / 2 + (a.children || b.children ? 0.2 : 0))(h);
    const mine = new Map<string, { x: number; y: number }>();
    for (const n of t.descendants()) {
      mine.set(n.data.id, { x: n.x - CARD_W / 2, y: n.y + CELL_HEAD + CELL_PAD });
    }
    const boxes = cellBoxes(g, mine);
    const all = [
      ...[...mine.values()].map((p) => ({ ...p, w: CARD_W, h: CARD_H })),
      ...boxes.values(),
    ];
    const shift = left - Math.min(...all.map((b) => b.x));
    for (const [id, p] of mine) pos.set(id, { x: p.x + shift, y: p.y });
    for (const [id, b] of boxes) cells.set(id, { ...b, x: b.x + shift });
    left = Math.max(...all.map((b) => b.x + b.w)) + shift + TREE_GAP;
  }
  const boxes = [
    ...[...pos.values()].map((p) => ({ ...p, w: CARD_W, h: CARD_H })),
    ...cells.values(),
  ];
  const h = boxes.length ? Math.max(...boxes.map((b) => b.y + b.h)) : 0;
  return { pos, cells, size: { w: Math.max(0, left - TREE_GAP), h } };
}

/** The boxes of the cells whose FT is in `pos`: around the FT and its members. */
function cellBoxes(g: MeshGraph, pos: Map<string, { x: number; y: number }>): Map<string, Box> {
  const out = new Map<string, Box>();
  for (const c of g.cells) {
    const cards = [c.ftId, ...c.memberIds].flatMap((id) => {
      const p = pos.get(id);
      return p ? [p] : [];
    });
    if (!pos.has(c.ftId)) continue;
    const head = c.kind === 'gateway' ? CELL_HEAD : 0;
    const x = Math.min(...cards.map((p) => p.x)) - CELL_PAD;
    const y = Math.min(...cards.map((p) => p.y)) - CELL_PAD - head;
    const r = Math.max(...cards.map((p) => p.x + CARD_W)) + CELL_PAD;
    const b = Math.max(...cards.map((p) => p.y + CARD_H)) + CELL_PAD + CELL_HEAD - head;
    out.set(c.ftId, { x, y, w: r - x, h: b - y });
  }
  return out;
}

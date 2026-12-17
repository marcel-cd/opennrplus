// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { meshGraph } from './mesh-graph.js';
import { type Box, CARD_H, CARD_W, layoutMesh } from './mesh-layout.js';
import { buildNetworkModel } from './network-model.js';
import { DIAG, GW, GW2, nodeRound, radioRound, VIEWS, view } from './testing/network-fixture.js';

const overlap = (a: Box, b: Box) =>
  a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
const card = (p: { x: number; y: number }): Box => ({ ...p, w: CARD_W, h: CARD_H });

/** A router with three children next to two leaves: the widest case of the bench. */
function wide() {
  const views = [
    ...VIEWS,
    view('dk3', 'DK3', 259),
    view('dk4', 'DK4', 261),
    view('dk5', 'DK5', 262),
  ];
  const diag = structuredClone(DIAG);
  diag.live.push(nodeRound('dk3', 257, -70), nodeRound('dk4', 257, -70), nodeRound('dk5', 7, -60));
  return meshGraph(buildNetworkModel(diag, [GW], views));
}

describe('the mesh drawn as a tree', () => {
  it('a child below its parent, no two cards on each other', () => {
    const g = wide();
    const l = layoutMesh(g);
    for (const v of g.vertices) {
      const p = l.pos.get(v.id)!;
      if (v.parentId) expect(p.y).toBeGreaterThan(l.pos.get(v.parentId)!.y + CARD_H);
    }
    const boxes = [...l.pos.values()].map(card);
    for (const [i, a] of boxes.entries()) {
      for (const b of boxes.slice(i + 1)) expect(overlap(a, b)).toBe(false);
    }
  });

  it('a cell’s box holds its FT and members, and no card of another', () => {
    const g = wide();
    const l = layoutMesh(g);
    for (const c of g.cells) {
      const box = l.cells.get(c.ftId)!;
      const inside = new Set([c.ftId, ...c.memberIds]);
      for (const [id, p] of l.pos) {
        const holds =
          p.x >= box.x &&
          p.y >= box.y &&
          p.x + CARD_W <= box.x + box.w &&
          p.y + CARD_H <= box.y + box.h;
        if (inside.has(id)) expect(holds).toBe(true);
        // A router's cell: no card but its own (the gateway's holds its routers' too).
        else if (c.ftId.startsWith('node:')) expect(overlap(card(p), box)).toBe(false);
      }
    }
  });

  it('two gateways side by side, apart', () => {
    const diag = {
      ...DIAG,
      live: [...DIAG.live, radioRound(8, [], GW2.id), nodeRound('dk3', 8, -50)],
    };
    const views = [...VIEWS, view('dk3', 'DK3', 259, GW2.id)];
    const g = meshGraph(buildNetworkModel(diag, [GW, GW2], views));
    const l = layoutMesh(g);
    const one = l.cells.get('gw:gw1')!;
    const two = l.cells.get('gw:gw2')!;
    expect(two.x).toBeGreaterThan(one.x + one.w);
    expect(l.pos.get('gw:gw1')!.y).toBe(l.pos.get('gw:gw2')!.y);
  });

  it('starts at the origin', () => {
    const l = layoutMesh(wide());
    expect(Math.min(...[...l.cells.values()].map((b) => b.x))).toBe(0);
    expect(Math.min(...[...l.cells.values()].map((b) => b.y))).toBe(0);
  });
});

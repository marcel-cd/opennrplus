// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { meshFlow } from './mesh-flow.js';
import { meshGraph } from './mesh-graph.js';
import { layoutMesh } from './mesh-layout.js';
import { cellLabel, detailOf, linkLabel, linkTip, roleOf, vertexFacts } from './mesh-text.js';
import { buildNetworkModel } from './network-model.js';
import { DIAG, GW, VIEWS } from './testing/network-fixture.js';

const g = meshGraph(buildNetworkModel(DIAG, [GW], VIEWS));
const v = (id: string) => g.vertices.find((x) => x.id === id)!;

describe('what a card says', () => {
  it('the role: gateway, router, else the airtime profile', () => {
    expect(roleOf(v('gw:gw1'))).toBe('gateway');
    expect(roleOf(v('node:th2'))).toBe('router');
    expect(roleOf(v('node:th1'))).toBe('battery');
    // Behind a router its profile is not reported.
    expect(roleOf(v('node:dk2'))).toBe('node');
  });

  it('an FT’s channel and children', () => {
    expect(detailOf(v('node:th2'), true)).toBe('channel 1677 · 1 child');
    expect(cellLabel(v('node:th2'))).toBe('Cell · channel 1677');
  });

  it('a node’s facts: its parent, hops, signal', () => {
    const f = Object.fromEntries(vertexFacts(v('node:dk2'), true, 'online'));
    expect(f.Parent).toBe('Thingy 2 (router)');
    expect(f.Hops).toBe('2');
    expect(f['Signal ↓ / ↑']).toBe('-35.0 dBm / —');
    expect(f.Status).toBe('Online');
    expect(f.Diagnostics).toBeUndefined();
  });

  it('a node that sends no diagnostics: said so, its hops from its parent', () => {
    const d = { ...DIAG, live: DIAG.live.filter((e) => e.deviceId !== 'th1') };
    const th1 = meshGraph(buildNetworkModel(d, [GW], VIEWS)).vertices.find(
      (x) => x.id === 'node:th1',
    )!;
    const f = Object.fromEntries(vertexFacts(th1, true, 'online'));
    expect([f.Diagnostics, f.Hops, f.Parent]).toEqual(['none from this node', '1', 'GW-Olimex']);
  });
});

describe('what a link says', () => {
  it('its margin; a weak one in words', () => {
    expect(linkLabel(v('node:dk1'))).toBe('24 dB');
    expect(linkLabel(v('node:th1'))).toBe('8 dB tight');
    expect(linkTip(v('node:dk1'))).toBe('↓ -37.5 dBm · ↑ -36.5 dBm · margin 24 dB (strong)');
  });

  it('behind a router: what the node hears', () => {
    expect(linkLabel(v('node:dk2'))).toBe('↓ -35.0 dBm');
  });
});

describe('the flow', () => {
  it('cells behind the cards, a link per child, its class by margin', () => {
    const f = meshFlow(g, layoutMesh(g), { on: true, liveness: () => 'offline', selected: null });
    expect(f.nodes.filter((n) => n.type === 'cell').every((n) => n.zIndex === -1)).toBe(true);
    expect(f.edges.map((e) => [e.target, e.data?.margin])).toEqual([
      ['node:dk1', 'strong'],
      ['node:th1', 'tight'],
      ['node:th2', 'strong'],
      ['node:dk2', 'unknown'],
    ]);
    // Offline: muted.
    const dk1 = f.nodes.find((n) => n.id === 'node:dk1');
    expect(dk1?.type === 'card' && dk1.data.muted).toBe(true);
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagnosticsState } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { meshGraph, meshKey } from './mesh-graph.js';
import { buildNetworkModel } from './network-model.js';
import { DIAG, GW, GW2, nodeRound, radioRound, VIEWS, view } from './testing/network-fixture.js';

const graph = (diag: DiagnosticsState | undefined, views = VIEWS, gws = [GW]) =>
  meshGraph(buildNetworkModel(diag, gws, views));
const parentOf = (g: ReturnType<typeof graph>, id: string) =>
  g.vertices.find((v) => v.id === `node:${id}`);

describe('the mesh as a tree per gateway', () => {
  it('a node below the FT it reports: the gateway or a router', () => {
    const g = graph(DIAG);
    expect(parentOf(g, 'dk1')).toMatchObject({ parentId: 'gw:gw1', link: 'live', kind: 'leaf' });
    expect(parentOf(g, 'th2')).toMatchObject({ parentId: 'gw:gw1', kind: 'router' });
    expect(parentOf(g, 'dk2')).toMatchObject({ parentId: 'node:th2', link: 'live' });
  });

  it('cells: the gateway’s and the router’s, each with its channel and members', () => {
    const g = graph(DIAG);
    expect(g.cells).toEqual([
      {
        ftId: 'gw:gw1',
        kind: 'gateway',
        memberIds: ['node:dk1', 'node:th1', 'node:th2'],
        channel: 1663,
      },
      { ftId: 'node:th2', kind: 'router', memberIds: ['node:dk2'], channel: 1677 },
    ]);
  });

  it('without diagnostics: every node below its gateway, assumed, no cells', () => {
    const g = graph(undefined);
    for (const id of ['dk1', 'th1', 'th2', 'dk2']) {
      expect(parentOf(g, id)).toMatchObject({ parentId: 'gw:gw1', link: 'assumed' });
    }
    expect(g.cells).toEqual([]);
  });

  it('a router without its own round: its child still below it, it below its gateway', () => {
    const d = { ...DIAG, live: DIAG.live.filter((e) => e.deviceId !== 'th2') };
    const g = graph(d);
    expect(parentOf(g, 'dk2')).toMatchObject({ parentId: 'node:th2', link: 'live' });
    // The radio still lists it as a child: a live link to the gateway.
    expect(parentOf(g, 'th2')).toMatchObject({ parentId: 'gw:gw1', kind: 'router' });
  });

  it('a node that stopped routing: its parent says so, the cell it reported last is over', () => {
    const d = structuredClone(DIAG);
    d.live[0]!.children = d.live[0]!.children.map((c) =>
      c.longId === 257 ? { ...c, ftMode: false } : c,
    );
    d.live = d.live.filter((e) => e.deviceId !== 'dk2');
    const g = graph(d);
    expect(parentOf(g, 'th2')).toMatchObject({ parentId: 'gw:gw1', kind: 'leaf' });
    expect(g.cells.map((c) => c.ftId)).toEqual(['gw:gw1']);
  });

  it('a loop of parents: broken below the gateway', () => {
    const d = structuredClone(DIAG);
    d.live = d.live.filter((e) => e.deviceId !== 'th2');
    d.live.push(nodeRound('th2', 260, -60));
    d.live[0]!.children = d.live[0]!.children.filter((c) => c.longId !== 257);
    const g = graph(d);
    const th2 = parentOf(g, 'th2');
    const dk2 = parentOf(g, 'dk2');
    // One of the two hangs below the gateway, the other below it.
    expect([th2?.parentId, dk2?.parentId].sort()).toEqual(['gw:gw1', 'node:th2']);
  });

  it('a node without any gateway: not drawn, listed', () => {
    const g = graph(undefined, [...VIEWS, view('x', 'Lost', 300, 'nope')]);
    expect(parentOf(g, 'x')).toBeUndefined();
    expect(g.unplaced.map((n) => n.name)).toEqual(['Lost']);
  });

  it('two gateways: two roots', () => {
    const d = { ...DIAG, live: [...DIAG.live, radioRound(8, [], GW2.id)] };
    const g = graph(d, [...VIEWS, view('dk3', 'DK3', 259, GW2.id)], [GW, GW2]);
    expect(g.vertices.filter((v) => v.parentId == null).map((v) => v.id)).toEqual([
      'gw:gw1',
      'gw:gw2',
    ]);
    expect(parentOf(g, 'dk3')).toMatchObject({ parentId: 'gw:gw2', link: 'assumed' });
  });
});

describe('the topology key', () => {
  it('the same for new values, another for a new parent', () => {
    const a = meshKey(graph(DIAG));
    const d = structuredClone(DIAG);
    d.live[1]!.sections.sync = { rssi_2: -40 };
    expect(meshKey(graph(d))).toBe(a);
    d.live = d.live.filter((e) => e.deviceId !== 'dk2');
    d.live.push(nodeRound('dk2', 7, -70));
    expect(meshKey(graph(d))).not.toBe(a);
  });
});

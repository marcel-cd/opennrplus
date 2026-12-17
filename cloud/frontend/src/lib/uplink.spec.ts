// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagnosticsState } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { buildNetworkModel } from './network-model.js';
import { DIAG, GW, nodeRound, VIEWS } from './testing/network-fixture.js';
import { marginOf, parentName } from './uplink.js';

const model = (diag: DiagnosticsState | undefined = DIAG) => buildNetworkModel(diag, [GW], VIEWS);
const off = () => buildNetworkModel(undefined, [GW], VIEWS);
const node = (m: ReturnType<typeof model>, id: string) => m.nodes.find((n) => n.device.id === id)!;

describe('a node’s parent and its link', () => {
  it('a child of the gateway: the gateway, the radio’s values', () => {
    const u = node(model(), 'dk1').up;
    expect(u.via).toBe('gateway');
    expect(u.gateway).toBe(GW);
    expect(parentName(u)).toBe('GW-Olimex');
    expect([u.down, u.up, u.snr, u.profile, u.lastSeenMs]).toEqual([-75, -73, 96, 'default', 900]);
  });

  it('a child of a router: the router, not the gateway', () => {
    const u = node(model(), 'dk2').up;
    expect(u.via).toBe('router');
    expect(u.router).toEqual({ id: 'th2', name: 'Thingy 2' });
    expect(parentName(u)).toBe('Thingy 2');
    // The gateway its data comes through, for "then on to".
    expect(u.gateway).toBe(GW);
  });

  it('a child of a router: ↓ its own, the rest not reported by the router', () => {
    const u = node(model(), 'dk2').up;
    expect(u.down).toBe(-70);
    expect([u.up, u.snr, u.profile, u.lastSeenMs]).toEqual([null, null, null, null]);
  });

  it('a router that reports its children: their values from its round', () => {
    const d = structuredClone(DIAG);
    const th2 = d.live.find((e) => e.deviceId === 'th2')!;
    th2.children = [{ longId: 260, rssi_2: -66, snr: 60, profile: 'default' }];
    const u = node(model(d), 'dk2').up;
    expect([u.up, u.snr, u.profile]).toEqual([-66, 60, 'default']);
  });

  it('without diagnostics: the gateway its data comes through', () => {
    const u = node(off(), 'dk2').up;
    expect(u.via).toBe('serving');
    expect(u.gateway).toBe(GW);
    expect([u.down, u.up, u.snr, u.profile]).toEqual([null, null, null, null]);
  });

  it('no round of its own yet, but the radio lists it: a child of the gateway', () => {
    const d = { ...DIAG, live: DIAG.live.filter((e) => e.deviceId !== 'th1') };
    const u = node(model(d), 'th1').up;
    expect(u.via).toBe('gateway');
    expect(u.profile).toBe('battery');
  });

  it('a parent nobody knows: the serving gateway', () => {
    const d = { ...DIAG, live: [...DIAG.live.filter((e) => e.deviceId !== 'dk2')] };
    d.live.push(nodeRound('dk2', 999, -70));
    expect(node(model(d), 'dk2').up.via).toBe('serving');
  });

  it('no gateway at all: none', () => {
    const m = buildNetworkModel(undefined, [], VIEWS);
    expect(node(m, 'dk1').up.via).toBe('none');
    expect(parentName(node(m, 'dk1').up)).toBe('—');
  });
});

describe('hops', () => {
  it('along the parents, not the route cost', () => {
    const m = model();
    expect(node(m, 'dk1').hops).toBe(1);
    expect(node(m, 'th2').hops).toBe(1);
    expect(node(m, 'dk2').hops).toBe(2);
  });

  it('unknown without diagnostics', () => {
    expect(node(off(), 'dk2').hops).toBeNull();
  });

  it('a node that sends no diagnostics: from the FT that lists it', () => {
    const d = { ...DIAG, live: DIAG.live.filter((e) => e.deviceId !== 'th1') };
    expect(node(model(d), 'th1').hops).toBe(1);
    // Behind a router that lists its children: one more.
    const r = structuredClone(DIAG);
    r.live = r.live.filter((e) => e.deviceId !== 'dk2');
    r.live.find((e) => e.deviceId === 'th2')!.children = [{ longId: 260, rssi_2: -66 }];
    const dk2 = node(model(r), 'dk2');
    expect([dk2.up.via, dk2.hops]).toEqual(['router', 2]);
    // Listed by nobody: unknown.
    const n = { ...DIAG, live: DIAG.live.filter((e) => e.deviceId !== 'dk2') };
    expect(node(model(n), 'dk2').hops).toBeNull();
  });
});

describe('a link’s margin', () => {
  it('in classes of the SNR (0.25 dB steps)', () => {
    expect(marginOf(null)).toBe('unknown');
    expect(marginOf(96)).toBe('strong');
    expect(marginOf(40)).toBe('good');
    expect(marginOf(39)).toBe('tight');
    expect(marginOf(19)).toBe('weak');
  });
});

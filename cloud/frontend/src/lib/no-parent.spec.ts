// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagnosticsState } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { buildNetworkModel } from './network-model.js';
import { DIAG, GW, nodeRound, radioRound, VIEWS } from './testing/network-fixture.js';

const T0 = new Date('2026-12-08T09:00:00Z');
const later = (s: number) => new Date(T0.getTime() + s * 1000);

/** The fixture's network with the router's child in the router's round. */
function diag(): DiagnosticsState {
  const d = structuredClone(DIAG);
  const th2 = d.live.find((e) => e.deviceId === 'th2');
  if (th2) th2.children = [{ longId: 260 }];
  return d;
}

const lost = (d: DiagnosticsState | undefined, views = VIEWS) =>
  buildNetworkModel(d, [GW], views)
    .nodes.filter((n) => n.noParent)
    .map((n) => n.device.id);

describe('a node known to have no parent', () => {
  it('none while every node is some FT’s child', () => {
    expect(lost(diag())).toEqual([]);
  });

  it('a node no FT lists, its own round gone: no parent', () => {
    const d = diag();
    d.live = d.live.filter((e) => e.deviceId !== 'dk1');
    d.live[0] = radioRound(7, d.live[0]?.children.filter((c) => c.longId !== 258) ?? []);
    expect(lost(d)).toEqual(['dk1']);
  });

  it('its own old round does not keep it: its parent’s newer round counts', () => {
    const d = diag();
    const radio = radioRound(7, d.live[0]?.children.filter((c) => c.longId !== 258) ?? []);
    d.live[0] = { ...radio, at: later(30) };
    expect(lost(d)).toEqual(['dk1']);
  });

  it('heard since its gateway’s last round: not known', () => {
    const d = diag();
    d.live = d.live.filter((e) => e.deviceId !== 'dk1');
    d.live[0] = radioRound(7, d.live[0]?.children.filter((c) => c.longId !== 258) ?? []);
    const views = VIEWS.map((v) =>
      v.device.id === 'dk1' ? { ...v, device: { ...v.device, lastSeenAt: later(5) } } : v,
    );
    expect(lost(d, views as typeof VIEWS)).toEqual([]);
  });

  it('its own round newer than its parent’s: not listed yet, not known', () => {
    const d = diag();
    d.live[0] = radioRound(7, d.live[0]?.children.filter((c) => c.longId !== 258) ?? []);
    d.live = d.live.map((e) =>
      e.deviceId === 'dk1' ? { ...nodeRound('dk1', 7, -75), at: later(5) } : e,
    );
    expect(lost(d)).toEqual([]);
  });

  it('a router that sends no rounds: its children are not seen, nothing is known', () => {
    const d = diag();
    d.live = d.live.filter((e) => e.deviceId !== 'th2' && e.deviceId !== 'dk2');
    expect(lost(d)).toEqual([]);
  });

  it('diagnostics off: nothing is known', () => {
    expect(lost({ ...diag(), on: false, live: [] })).toEqual([]);
    expect(lost(undefined)).toEqual([]);
  });
});

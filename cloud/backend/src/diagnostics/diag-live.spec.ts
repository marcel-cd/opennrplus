// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagUplink } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { DiagLiveStore } from './diag-live.js';

const ts = new Date();
const rep = (source: DiagUplink['source'], seq: number, full: boolean, ...s: [string, object][]) =>
  ({
    ts,
    source,
    seq,
    full,
    sections: s.map(([section, data]) => ({ section, data })),
  }) as DiagUplink;

describe('DiagLiveStore', () => {
  it("merges a node's changes and adds up its counters", () => {
    const l = new DiagLiveStore();
    l.apply(rep('node', 1, true, ['mac', { state: 5, mcs: 3 }], ['data', { tbs: 10 }]), 'g', 'n');
    const e = l.apply(
      rep('node', 2, false, ['sync', { rssi_2: -67 }], ['data', { tbs: 2 }]),
      'g',
      'n',
    );
    expect(e.sections).toEqual({
      mac: { state: 5, mcs: 3 },
      data: { tbs: 12 },
      sync: { rssi_2: -67 },
    });
    expect(e.rounds).toBe(2);
    expect(e.approx).toBe(false);
  });

  it("drops a node's section that its next full round no longer has", () => {
    const l = new DiagLiveStore();
    l.apply(rep('node', 1, true, ['mac', { state: 5 }], ['cell', { carrier: 1667 }]), 'g', 'n');
    // It stopped routing: no `cell` any more. Changes alone do not say so.
    expect(
      l.apply(rep('node', 2, false, ['sync', { rssi_2: -67 }]), 'g', 'n').sections.cell,
    ).toEqual({
      carrier: 1667,
    });
    // The full round in two Reports: the second one keeps the first one's.
    l.apply(rep('node', 11, true, ['mac', { state: 5 }]), 'g', 'n');
    const e = l.apply(rep('node', 11, true, ['sync', { rssi_2: -66 }]), 'g', 'n');
    expect(e.sections).toEqual({ mac: { state: 5 }, sync: { rssi_2: -66 } });
  });

  it('counts a round once though its sections come in several Reports', () => {
    const l = new DiagLiveStore();
    l.apply(rep('radio', 7, true, ['mac', { frame: 1 }]), 'g', null);
    const e = l.apply(rep('radio', 7, true, ['fmap', { pitch: 8 }]), 'g', null);
    expect(e.rounds).toBe(1);
    expect(Object.keys(e.sections)).toEqual(['mac', 'fmap']);
  });

  it("keeps the radio's children of the last two rounds", () => {
    const l = new DiagLiveStore();
    l.apply(rep('radio', 1, true, ['child', { longId: 263 }]), 'g', null);
    l.apply(rep('radio', 1, true, ['child', { longId: 264 }]), 'g', null);
    l.apply(rep('radio', 2, true, ['child', { longId: 263 }]), 'g', null);
    expect(l.apply(rep('radio', 2, true, ['mac', {}]), 'g', null).children).toHaveLength(2);
    const e = l.apply(rep('radio', 3, true, ['child', { longId: 263 }]), 'g', null);
    expect(e.children).toEqual([{ longId: 263 }]);
  });

  it('keeps the gateway and each node apart, and forgets all when cleared', () => {
    const l = new DiagLiveStore();
    l.apply(rep('host', 1, true, ['host', { uptimeS: 5 }]), 'g', null);
    l.apply(rep('radio', 1, true, ['mac', {}]), 'g', null);
    l.apply(rep('node', 1, true, ['mac', {}]), 'g', 'n1');
    l.apply(rep('node', 1, true, ['mac', {}]), 'g', 'n2');
    expect(l.list(90_000)).toHaveLength(4);
    l.clear();
    expect(l.list(90_000)).toEqual([]);
  });

  it('leaves out a reporter not heard for too long, and takes it back with its next round', () => {
    const l = new DiagLiveStore();
    const e = l.apply(rep('node', 1, true, ['mac', { mcs: 3 }]), 'g', 'n1');
    const t = e.at.getTime();
    expect(l.list(90_000, t + 90_000)).toHaveLength(1);
    expect(l.list(90_000, t + 90_001)).toEqual([]);
    // Its next round goes on from what it had.
    const again = l.apply(rep('node', 2, false, ['sync', { rssi_2: -50 }]), 'g', 'n1');
    expect(again.sections).toEqual({ mac: { mcs: 3 }, sync: { rssi_2: -50 } });
    expect(l.list(90_000)).toHaveLength(1);
  });
});

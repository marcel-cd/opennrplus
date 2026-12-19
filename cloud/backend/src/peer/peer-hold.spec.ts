// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { PEER_HOLD_MAX, PeerHold } from './peer-hold.js';

// What the cloud holds per gateway that is away (doc/cloud/peer.org).

function clock(start = 1_000) {
  const c = { t: start, now: () => c.t };
  return c;
}

describe('the hold for a gateway that is away', () => {
  it('gives back what it holds, oldest first, once', () => {
    const c = clock();
    const hold = new PeerHold<{ until: number; n: number }>(c.now);
    hold.put('a', { until: 5_000, n: 1 });
    hold.put('a', { until: 5_000, n: 2 });
    hold.put('b', { until: 5_000, n: 3 });
    expect(hold.gateways()).toEqual(['a', 'b']);
    expect(hold.take('a').map((i) => i.n)).toEqual([1, 2]);
    expect(hold.take('a')).toEqual([]);
    expect(hold.gateways()).toEqual(['b']);
  });

  it(`holds ${PEER_HOLD_MAX} per gateway: one more pushes the oldest out`, () => {
    const hold = new PeerHold<{ until: number; n: number }>(clock().now);
    for (let n = 0; n < PEER_HOLD_MAX; n++) {
      expect(hold.put('a', { until: 5_000, n })).toBeUndefined();
    }
    expect(hold.put('a', { until: 5_000, n: PEER_HOLD_MAX })).toMatchObject({ n: 0 });
    expect(hold.count('a')).toBe(PEER_HOLD_MAX);
    expect(hold.put('b', { until: 5_000, n: 99 })).toBeUndefined(); // each gateway its own
    expect(hold.take('a')[0]).toMatchObject({ n: 1 });
  });

  it('sweeps out what is over, everywhere, and keeps the rest', () => {
    const c = clock();
    const hold = new PeerHold<{ until: number; n: number }>(c.now);
    hold.put('a', { until: 2_000, n: 1 });
    hold.put('a', { until: 3_000, n: 2 });
    hold.put('b', { until: 2_000, n: 3 });
    c.t = 1_999;
    expect(hold.sweep()).toEqual([]);
    c.t = 2_000; // its life reached: over
    expect(
      hold
        .sweep()
        .map((i) => i.n)
        .sort(),
    ).toEqual([1, 3]);
    expect(hold.gateways()).toEqual(['a']);
    expect(hold.take('a').map((i) => i.n)).toEqual([2]);
  });
});

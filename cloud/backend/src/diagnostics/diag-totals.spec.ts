// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { DiagTotals } from './diag-totals.js';

describe('DiagTotals', () => {
  it('adds the rises to the last full round', () => {
    const t = new DiagTotals();
    expect(t.apply('n', 1, true, 'data', { tbs: 10, acked: 9 })).toEqual({
      data: { tbs: 10, acked: 9 },
      approx: false,
    });
    expect(t.apply('n', 2, false, 'data', { tbs: 3, acked: 0 }).data).toEqual({
      tbs: 13,
      acked: 9,
    });
    // round 3 had no data section (nothing rose); round 4 adds on
    t.apply('n', 3, false, 'sync', { rssi_2: -70 });
    expect(t.apply('n', 4, false, 'data', { tbs: 1, acked: 2 })).toEqual({
      data: { tbs: 14, acked: 11 },
      approx: false,
    });
  });

  it('marks a missing round approximate until the next full one', () => {
    const t = new DiagTotals();
    t.apply('n', 1, true, 'net', { out: 5 });
    expect(t.apply('n', 3, false, 'net', { out: 2 })).toEqual({ data: { out: 7 }, approx: true });
    expect(t.apply('n', 4, false, 'net', { out: 1 }).approx).toBe(true);
    expect(t.apply('n', 11, true, 'net', { out: 20 })).toEqual({
      data: { out: 20 },
      approx: false,
    });
  });

  it('knows nothing after a restart until a full round', () => {
    const t = new DiagTotals();
    expect(t.apply('n', 5, false, 'macStats', { raTx: 2 }).approx).toBe(true);
    expect(t.apply('n', 5, false, 'mac', { role: 1 })).toEqual({
      data: { role: 1 },
      approx: false,
    });
  });

  it('a new command starts full at round 1', () => {
    const t = new DiagTotals();
    t.apply('n', 7, false, 'data', { tbs: 1 });
    expect(t.apply('n', 1, true, 'data', { tbs: 4 })).toEqual({ data: { tbs: 4 }, approx: false });
    expect(t.apply('n', 2, false, 'data', { tbs: 1 })).toEqual({ data: { tbs: 5 }, approx: false });
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { JoinLogItem } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { refusals, refusalWhy, USED_UP } from './join-refusals.js';

/** An entry of GW-01's log; `t` unix seconds. */
function e(seq: number, t: number, event: JoinLogItem['event'], more: Partial<JoinLogItem> = {}) {
  return {
    gatewayCode: 'GW-01',
    seq,
    t,
    at: new Date(t * 1000),
    event,
    eui64: null,
    detail: 0,
    reason: null,
    how: null,
    receivedAt: new Date(t * 1000 + 500),
    ...more,
  } satisfies JoinLogItem;
}

// The button's window (120 s) let one node in; a second one came a second later.
const T = 1_796_715_312;
const log: JoinLogItem[] = [
  e(10, T, 'window_open', { how: 'local', detail: 120 }),
  e(11, T + 34, 'window_closed', { how: 'local' }),
  e(12, T + 34, 'admitted', { eui64: '123d9b633a0f72c1', detail: 1 }),
  e(13, T + 35, 'refused', { eui64: '622f1e4e1e45a506', detail: 2, reason: 'joining closed' }),
];
const refused = log[3] as JoinLogItem;

describe('why a gateway turned a node away', () => {
  it('the button’s window was used up by the node before', () => {
    expect(refusalWhy(refused, log)).toBe(USED_UP);
  });

  it('after the window’s time was up anyway: joining was closed', () => {
    const late = e(13, T + 300, 'refused', { eui64: '622f1e4e1e45a506', detail: 2 });
    expect(refusalWhy(late, [...log.slice(0, 3), late])).toBe('joining was closed');
  });

  it('the window closed by its time, no admission: joining was closed', () => {
    const plain = [
      e(10, T, 'window_open', { how: 'local', detail: 120 }),
      e(11, T + 120, 'window_closed', { how: 'local' }),
      e(12, T + 130, 'refused', { detail: 2 }),
    ];
    expect(refusalWhy(plain[2] as JoinLogItem, plain)).toBe('joining was closed');
  });

  it('the other reasons in words, the gateway’s own if the code is new', () => {
    expect(refusalWhy(e(1, T, 'refused', { detail: 1 }), [])).toMatch(/another key/);
    expect(refusalWhy(e(1, T, 'refused', { detail: 3 }), [])).toMatch(/no room/);
    expect(refusalWhy(e(1, T, 'refused', { detail: 4 }), [])).toMatch(/no network yet/);
    expect(refusalWhy(e(1, T, 'refused', { detail: 5 }), [])).toBe('it is blocked');
    expect(refusalWhy(e(1, T, 'refused', { detail: 6 }), [])).toMatch(/removed at the gateway/);
    expect(refusalWhy(e(1, T, 'refused', { detail: 9, reason: 'odd' }), [])).toBe('odd');
    expect(refusalWhy(e(1, T, 'edhoc_failed', { detail: -22 }), [])).toMatch(/EDHOC error -22/);
  });
});

describe('the attempts turned away', () => {
  const again = e(14, T + 95, 'refused', { eui64: '622f1e4e1e45a506', detail: 2 });

  it('one line per node, gateway and reason, with how often; newest first', () => {
    const out = refusals([...log, again], 0);
    expect(out).toHaveLength(1);
    expect(out[0]).toMatchObject({ eui64: '622f1e4e1e45a506', why: USED_UP, times: 2 });
    expect(out[0]?.at).toBe((T + 95) * 1000);
  });

  it('only since the given time, only at the gateways asked for', () => {
    expect(refusals(log, (T + 36) * 1000)).toHaveLength(0);
    expect(refusals(log, 0, new Set(['GW-02']))).toHaveLength(0);
    expect(refusals(log, 0, new Set(['GW-01']))).toHaveLength(1);
  });

  it('a gateway without unix time: when the cloud got the entry', () => {
    const boot = { ...e(1, 812, 'refused', { detail: 3 }), at: null };
    expect(refusals([boot], 0)[0]?.at).toBe(boot.receivedAt.getTime());
  });
});

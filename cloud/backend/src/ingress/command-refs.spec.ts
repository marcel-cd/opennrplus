// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { COMMAND_REF_KEEP_MS, CommandRefs } from './command-refs.js';

const EUI = '128567378726f2b2';
const node = { eui64Hex: EUI, gatewayCode: 'GW-01', app: false };

describe('the cloud’s references for confirmed messages to nodes', () => {
  it('gives each message a fresh number and finds it once', () => {
    const refs = new CommandRefs(() => 0, 7);
    const a = refs.issue(node);
    const b = refs.issue({ ...node, app: true, correlationData: Buffer.from('order-1') });
    expect([a, b]).toEqual([7, 8]);
    expect(refs.take(b, EUI, 'GW-01')).toEqual({
      ...node,
      app: true,
      correlationData: Buffer.from('order-1'),
    });
    expect(refs.take(b, EUI, 'GW-01')).toBeNull(); // a repeated result
    expect(refs.take(a, EUI, 'GW-01')).toEqual(node);
  });

  it('never gives 0 (no reference): after 2^32 - 1 comes 1', () => {
    const refs = new CommandRefs(() => 0, 0xffffffff);
    expect(refs.issue(node)).toBe(0xffffffff);
    expect(refs.issue(node)).toBe(1);
  });

  it('starts somewhere between 1 and 2^32 - 1', () => {
    for (let i = 0; i < 50; i++) {
      const ref = new CommandRefs().issue(node);
      expect(ref).toBeGreaterThanOrEqual(1);
      expect(ref).toBeLessThanOrEqual(0xffffffff);
    }
  });

  it('forgets a reference after ten minutes', () => {
    let t = 0;
    const refs = new CommandRefs(() => t, 1);
    const old = refs.issue(node);
    t = COMMAND_REF_KEEP_MS - 1;
    const young = refs.issue(node);
    t = COMMAND_REF_KEEP_MS;
    expect(refs.take(old, EUI, 'GW-01')).toBeNull();
    expect(refs.take(young, EUI, 'GW-01')).toEqual(node);
  });

  it('does not take a result of another node or through another gateway', () => {
    const refs = new CommandRefs(() => 0, 1);
    const ref = refs.issue(node);
    expect(refs.take(ref, '0000000000000001', 'GW-01')).toBeNull();
    expect(refs.take(ref, EUI, 'GW-02')).toBeNull();
    expect(refs.take(ref, EUI, 'GW-01')).toEqual(node);
  });

  it('unknown reference: nothing', () => {
    expect(new CommandRefs().take(42, EUI, 'GW-01')).toBeNull();
  });
});

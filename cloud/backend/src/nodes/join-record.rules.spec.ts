// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import {
  NEED_ANSWER_INTERVAL_MS,
  NeedLimiter,
  needRefusal,
  type RecordReport,
  recordVerdict,
} from './join-record.rules.js';

/** A report with a record from GW-02, the cloud's record held by GW-01. */
const fromAnother: RecordReport = {
  change: 'record',
  hasRecord: true,
  reporter: 'GW-02',
  holder: 'GW-01',
  stored: true,
};

describe('recordVerdict: which report wins (plan 2.9)', () => {
  it('a join made a new record: admitted and rejoined always win', () => {
    for (const change of ['admitted', 'rejoined'] as const) {
      expect(recordVerdict({ ...fromAnother, change })).toBe('take');
      expect(recordVerdict({ ...fromAnother, change, holder: null })).toBe('take');
      expect(recordVerdict({ ...fromAnother, change, holder: null, stored: false })).toBe('take');
    }
  });

  it('an update the node answered: keys and record win from any gateway', () => {
    // The node answers only under numbers above all it has seen: that record is the newest.
    for (const change of ['keys', 'record'] as const) {
      expect(recordVerdict({ ...fromAnother, change })).toBe('take');
      expect(recordVerdict({ ...fromAnother, change, reporter: 'GW-01' })).toBe('take');
      expect(recordVerdict({ ...fromAnother, change, holder: null, stored: false })).toBe('take');
    }
  });

  it('a sync is the copy a gateway has: taken from the holder', () => {
    expect(recordVerdict({ ...fromAnother, change: 'sync', reporter: 'GW-01' })).toBe('take');
  });

  it('... and from any gateway while the cloud has none or the holder is gone', () => {
    expect(recordVerdict({ ...fromAnother, change: 'sync', holder: null, stored: false })).toBe(
      'take',
    );
    // Its gateway was released or replaced: whoever reports next holds it.
    expect(recordVerdict({ ...fromAnother, change: 'sync', holder: null })).toBe('take');
  });

  it('... but a copy from another gateway does not replace the holder’s', () => {
    expect(recordVerdict({ ...fromAnother, change: 'sync' })).toBe('stale');
  });

  it('a report without a record changes nothing, whatever the change', () => {
    const changes = ['admitted', 'rejoined', 'keys', 'record', 'sync', 'removed', 'need'] as const;
    for (const change of changes) {
      expect(recordVerdict({ ...fromAnother, change, hasRecord: false, reporter: 'GW-01' })).toBe(
        'none',
      );
    }
  });

  it('removed, pending and need carry no record: one sent with them is not taken', () => {
    for (const change of ['removed', 'pending', 'need'] as const) {
      expect(recordVerdict({ ...fromAnother, change, reporter: 'GW-01' })).toBe('none');
    }
  });
});

describe('needRefusal: whose record a gateway may ask for', () => {
  const joined = { claimState: 'committed', longRdId: 0x0102 };

  it('a node joined in this network, with its Long RD ID or without one', () => {
    expect(needRefusal(joined, 0x0102)).toBeNull();
    expect(needRefusal(joined, 0)).toBeNull();
  });

  it('not an unknown node', () => {
    expect(needRefusal(undefined, 0x0102)).toMatch(/unknown/);
  });

  it('not one that is not joined: released, waiting, blocked', () => {
    for (const claimState of ['unclaimed', 'pending_admin', 'blocked']) {
      expect(needRefusal({ claimState, longRdId: 0x0102 }, 0x0102)).toMatch(/not joined/);
    }
  });

  it('not under another Long RD ID than the registry has', () => {
    expect(needRefusal(joined, 0x0103)).toMatch(/Long RD ID/);
    expect(needRefusal({ claimState: 'committed', longRdId: null }, 0x0102)).toMatch(/Long RD ID/);
  });
});

describe('NeedLimiter: one answer per gateway and node a minute', () => {
  it('answers once, then again after the interval', () => {
    const l = new NeedLimiter();
    expect(l.allow('GW-01/aa', 0)).toBe(true);
    expect(l.allow('GW-01/aa', 1)).toBe(false);
    expect(l.allow('GW-01/aa', NEED_ANSWER_INTERVAL_MS - 1)).toBe(false);
    expect(l.allow('GW-01/aa', NEED_ANSWER_INTERVAL_MS)).toBe(true);
  });

  it('counts each gateway and each node on its own', () => {
    const l = new NeedLimiter();
    expect(l.allow('GW-01/aa', 0)).toBe(true);
    expect(l.allow('GW-02/aa', 0)).toBe(true);
    expect(l.allow('GW-01/bb', 0)).toBe(true);
    expect(l.allow('GW-02/aa', 10)).toBe(false);
  });

  it('does not grow without end, and forgets no key it still holds back', () => {
    const l = new NeedLimiter(1000, 3);
    expect(l.allow('a', 0)).toBe(true);
    expect(l.allow('b', 500)).toBe(true);
    expect(l.allow('c', 900)).toBe(true);
    // Full: the one past its interval goes, the others still count.
    expect(l.allow('d', 1100)).toBe(true);
    expect(l.allow('b', 1200)).toBe(false);
    expect(l.allow('c', 1300)).toBe(false);
  });
});

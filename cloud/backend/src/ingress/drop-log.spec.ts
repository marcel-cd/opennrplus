// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { DropLog, describeEui } from './drop-log.js';

describe('DropLog', () => {
  it('notes a node once per interval', () => {
    const d = new DropLog(60_000);
    expect(d.shouldLog('a', 0)).toBe(true);
    expect(d.shouldLog('a', 59_999)).toBe(false);
    expect(d.shouldLog('b', 59_999)).toBe(true);
    expect(d.shouldLog('a', 60_000)).toBe(true);
    expect(d.shouldLog('a', 60_001)).toBe(false);
  });

  it('stays bounded', () => {
    const d = new DropLog(60_000, 3);
    for (const k of ['a', 'b', 'c']) expect(d.shouldLog(k, 0)).toBe(true);
    // Full, all recent: the map starts over, the new key is noted.
    expect(d.shouldLog('d', 10)).toBe(true);
    expect(d.shouldLog('a', 20)).toBe(true);
    expect(d.shouldLog('d', 30)).toBe(false);
  });
});

describe('describeEui', () => {
  it('names the Long RD ID behind a pseudo EUI-64', () => {
    expect(describeEui('024F4E5212345678')).toBe(
      '024f4e5212345678 (pseudo EUI-64 of Long RD ID 0x12345678)',
    );
    expect(describeEui('f4ce360012345678')).toBe('f4ce360012345678');
  });
});

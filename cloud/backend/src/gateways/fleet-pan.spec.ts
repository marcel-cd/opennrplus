// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import {
  FIRST_ALLOCATABLE_PAN,
  LAST_ALLOCATABLE_PAN,
  pickNextPan,
  RESERVED_PANS,
} from './fleet-pan.js';

describe('pickNextPan', () => {
  it('starts the very first allocation at FIRST_ALLOCATABLE_PAN (0x1000)', () => {
    expect(pickNextPan(null)).toBe(FIRST_ALLOCATABLE_PAN);
  });

  it('treats "below the start band" the same as null — bumps up to 0x1000', () => {
    expect(pickNextPan(0x0123)).toBe(FIRST_ALLOCATABLE_PAN);
  });

  it('advances by one from the current max', () => {
    expect(pickNextPan(0x1000)).toBe(0x1001);
    expect(pickNextPan(0x2345)).toBe(0x2346);
  });

  it('skips 0xCAFE — the lab/dev default PAN must stay free', () => {
    expect(pickNextPan(0xcafd)).toBe(0xcaff);
  });

  it('refuses to allocate past LAST_ALLOCATABLE_PAN (0xFFFD)', () => {
    // 0xFFFE (IEEE reserved) and 0xFFFF (broadcast) are the only values
    // above LAST_ALLOCATABLE_PAN, and both are reserves — so the next
    // candidate after 0xFFFD must throw rather than land on a reserved
    // slot or wrap.
    expect(() => pickNextPan(LAST_ALLOCATABLE_PAN)).toThrow(/exhausted/);
  });

  it('keeps the reserved PANs reserved', () => {
    expect(RESERVED_PANS.has(0x0000)).toBe(true);
    expect(RESERVED_PANS.has(0xcafe)).toBe(true);
    expect(RESERVED_PANS.has(0xfffe)).toBe(true);
    expect(RESERVED_PANS.has(0xffff)).toBe(true);
  });
});

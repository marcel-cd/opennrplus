// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { diffLines } from './diff';

describe('the differences of two texts', () => {
  it('a changed line is removed and added, the rest the same', () => {
    const d = diffLines('a\nb\nc', 'a\nB\nc\nd');
    expect(d.map((l) => `${l.k} ${l.text}`)).toEqual([
      'same a',
      'del b',
      'add B',
      'same c',
      'add d',
    ]);
  });
  it('the same text: nothing removed or added', () => {
    expect(diffLines('x\ny', 'x\ny').every((l) => l.k === 'same')).toBe(true);
  });
});

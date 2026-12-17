// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { EXAMPLES } from './examples';
import { packText, unpackText } from './share';

describe('a scenario as a link', () => {
  for (const ex of EXAMPLES) {
    it(`${ex.id}: packed and unpacked, the same text`, async () => {
      const hash = await packText(ex.text);
      expect(hash).toMatch(/^s=[A-Za-z0-9_-]+$/);
      expect(await unpackText(`#${hash}`)).toBe(ex.text);
    });
  }

  it('takes non-ASCII text, and says null for a broken link', async () => {
    const t = '# Halle — Süd\nworld 1 0 45\n';
    expect(await unpackText(await packText(t))).toBe(t);
    expect(await unpackText('#s=@@@')).toBeNull();
    expect(await unpackText('#s=AAAA')).toBeNull();
    expect(await unpackText('')).toBeNull();
  });
});

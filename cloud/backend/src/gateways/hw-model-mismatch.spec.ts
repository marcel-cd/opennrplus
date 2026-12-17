// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { hwModelMismatch } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';

// The predicate behind the gw/status `hw_model_mismatch` audit. `reported` =
// gw/status.hw_model; `registered` = the model copied from the registry.
describe('hwModelMismatch', () => {
  it('flags a real mismatch (wrong firmware for the registered model)', () => {
    expect(hwModelMismatch(4, 5)).toBe(true);
  });

  it('passes when reported matches the registered model', () => {
    expect(hwModelMismatch(4, 4)).toBe(false);
  });

  it('treats reported 0 / null as unset (dev board / older firmware) — never a mismatch', () => {
    expect(hwModelMismatch(0, 4)).toBe(false);
    expect(hwModelMismatch(null, 4)).toBe(false);
    expect(hwModelMismatch(undefined, 4)).toBe(false);
  });

  it('cannot check an unclaimed / unknown gateway (registered null)', () => {
    expect(hwModelMismatch(4, null)).toBe(false);
    expect(hwModelMismatch(4, undefined)).toBe(false);
  });
});

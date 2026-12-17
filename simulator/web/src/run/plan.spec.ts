// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { pieces, plan, planMs, RUN_STEP_MS } from './plan';

describe('what a run feeds the engine', () => {
  it('the settings file first, then the scenario, each line with its number', () => {
    const f = plan('start\nrun 100', 'CONFIG_ONRP_NET_MCS=2');
    expect(f.map((x) => [x.cmd, x.line, x.settings])).toEqual([
      ['CONFIG_ONRP_NET_MCS=2', 0, true],
      ['start', 0, false],
      ['run 100', 1, false],
    ]);
  });

  it('a run in steps of a multiple of 100 ms, the rest last', () => {
    expect(RUN_STEP_MS % 100).toBe(0);
    const f = plan(`run ${3 * RUN_STEP_MS + 250}`, '').filter((x) => !x.settings);
    expect(f.map((x) => x.cmd)).toEqual([...Array(3).fill(`run ${RUN_STEP_MS}`), 'run 250']);
    expect(planMs(f)).toBe(3 * RUN_STEP_MS + 250);
  });

  it('a run the engine reads otherwise (hex, octal, too large) is fed as it is', () => {
    for (const r of ['run 0x1000', 'run 0100', 'run 99999999999']) {
      expect(
        plan(r, '')
          .filter((x) => !x.settings)
          .map((x) => x.cmd),
      ).toEqual([r]);
    }
  });

  it('a line in pieces of 159 octets, as fgets() into 160 reads it', () => {
    expect(pieces('x'.repeat(158))).toHaveLength(1);
    expect(pieces('x'.repeat(159)).map((p) => p.length)).toEqual([159]);
    expect(pieces('x'.repeat(320)).map((p) => p.length)).toEqual([159, 159, 2]);
  });
});

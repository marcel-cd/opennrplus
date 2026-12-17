// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { rows, SUMMARY_FIELDS } from './compare';
import type { Summary } from './events';

const base: Summary = {
  t: 0,
  span_s: 1800,
  nodes: 26,
  linked: 26,
  up_s: 76,
  routers: 3,
  deepest: 3,
  sent: 1320,
  delivered: 1320,
  lost: 0,
  dup: 0,
  delivered_pm: 1000,
  lat_p50: 370,
  lat_p95: 1257,
  lat_max: 12557,
  problems: 0,
  hints: 2,
};

const winnerOf = (a: Summary, b: Summary, key: string) =>
  rows(SUMMARY_FIELDS, a, b).find((r) => r.field.key === key)?.winner;

describe('two summaries side by side', () => {
  it('lower latency, fewer problems: better', () => {
    expect(winnerOf(base, { ...base, lat_p50: 357 }, 'lat_p50')).toBe('b');
    expect(winnerOf(base, { ...base, problems: 1 }, 'problems')).toBe('a');
  });

  it('counts that grow with the network are judged only at the same size', () => {
    const bigger = { ...base, nodes: 27, linked: 27, sent: 1500, delivered: 1500 };
    expect(winnerOf(base, bigger, 'delivered')).toBeNull();
    expect(winnerOf(base, bigger, 'linked')).toBeNull();
    expect(winnerOf(base, { ...base, linked: 25 }, 'linked')).toBe('a');
  });

  it('a network not yet up is worse than any time', () => {
    expect(winnerOf(base, { ...base, up_s: -1 }, 'up_s')).toBe('a');
  });
});

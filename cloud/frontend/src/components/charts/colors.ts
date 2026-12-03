// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// Initial size passed to every ResponsiveContainer. Recharts'
// default is `{width: -1, height: -1}` — those negatives produce a
// console warning on every first paint while ResizeObserver hasn't
// fired yet. Any positive pair silences the noise without changing
// final rendered dimensions (the observer overrides on the very
// next tick).
export const CHART_INITIAL_DIMENSION = { width: 300, height: 200 } as const;

// Chart palette. Sized at 8 hues — enough for
// per-team / per-source-field colour splits without sliding into
// near-indistinguishable shades. Picked from oklch space for
// roughly equal perceived lightness, so legends read evenly.
export const CHART_COLORS = [
  '#1d4ed8', // the UI's accent (plan 6.3a)
  '#10b981', // emerald
  '#f59e0b', // amber
  '#a855f7', // violet
  '#ef4444', // red
  '#14b8a6', // teal
  '#eab308', // yellow
  '#6366f1', // indigo
];

export function colorFor(idx: number): string {
  return CHART_COLORS[idx % CHART_COLORS.length] ?? CHART_COLORS[0]!;
}

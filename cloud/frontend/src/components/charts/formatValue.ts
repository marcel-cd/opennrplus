// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

export type ChartValueFormat = 'number' | 'duration_s' | 'percent';

/**
 * Format a chart's measure value for the Y axis + tooltip. `duration_s` turns
 * raw seconds into compact "45s / 31m / 3h 04m" instead of a meaningless big
 * number; `percent` scales a 0–1 fraction.
 */
export function formatChartValue(v: unknown, fmt: ChartValueFormat = 'number'): string {
  const n = typeof v === 'number' ? v : Number(v);
  if (!Number.isFinite(n)) return v == null ? '' : String(v);
  if (fmt === 'duration_s') return formatDurationS(n);
  if (fmt === 'percent') return `${Math.round(n * 100)}%`;
  return n.toLocaleString();
}

function formatDurationS(s: number): string {
  const sec = Math.round(s);
  if (sec < 60) return `${sec}s`;
  const m = Math.round(sec / 60);
  if (m < 60) return `${m}m`;
  const h = Math.floor(m / 60);
  const rm = m % 60;
  return rm ? `${h}h ${String(rm).padStart(2, '0')}m` : `${h}h`;
}

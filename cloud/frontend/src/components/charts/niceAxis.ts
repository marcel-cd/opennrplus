// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

export interface NiceAxis {
  domain: [number, number];
  ticks: number[];
  digits: number;
}

/** 1, 2 or 5 times a power of ten, at least `x`. */
function niceStep(x: number): number {
  const p = 10 ** Math.floor(Math.log10(x));
  const f = x / p;
  return (f <= 1 ? 1 : f <= 2 ? 2 : f <= 5 ? 5 : 10) * p;
}

/**
 * A Y axis that spans the data but at least `minSpan` (a sensor's noise
 * stays flat instead of filling the chart), with about four round ticks.
 * Undefined without a finite value.
 */
export function niceAxis(
  rows: Array<Record<string, unknown>>,
  field: string,
  minSpan: number,
): NiceAxis | undefined {
  const vals = rows.map((r) => r[field]).filter((v): v is number => Number.isFinite(v));
  if (vals.length === 0) return undefined;
  let lo = Math.min(...vals);
  let hi = Math.max(...vals);
  if (hi - lo < minSpan) {
    const mid = (lo + hi) / 2;
    lo = mid - minSpan / 2;
    hi = mid + minSpan / 2;
  }
  const step = niceStep((hi - lo) / 3);
  lo = Math.floor(lo / step) * step;
  hi = Math.ceil(hi / step) * step;
  const digits = step >= 1 ? 0 : Math.ceil(-Math.log10(step));
  const ticks: number[] = [];
  for (let v = lo; v <= hi + step / 2; v += step) ticks.push(Number(v.toFixed(digits)));
  return { domain: [lo, hi], ticks, digits };
}

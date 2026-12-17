// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  CartesianGrid,
  Line,
  LineChart as ReLineChart,
  ResponsiveContainer,
  Tooltip,
  XAxis,
  YAxis,
} from 'recharts';
import { CHART_INITIAL_DIMENSION, colorFor } from './colors.js';
import { useXTickFormatter } from './formatTick.js';
import { type ChartValueFormat, formatChartValue } from './formatValue.js';
import { niceAxis } from './niceAxis.js';

interface Props {
  rows: Array<Record<string, unknown>>;
  xField: string;
  yField: string;
  colorBy?: string;
  valueFormat?: ChartValueFormat;
  /** After each value in the axis and the tooltip ("°C"). */
  unit?: string;
  /** The Y axis spans the data but at least this (a temperature: 1 °C),
   * instead of 0 to the maximum. */
  minSpan?: number;
}

export function LineChart({ rows, xField, yField, colorBy, valueFormat, unit, minSpan }: Props) {
  const formatXTick = useXTickFormatter();
  const fmtY = (v: unknown) => `${formatChartValue(v, valueFormat)}${unit ? ` ${unit}` : ''}`;
  const axis = minSpan != null && !colorBy ? niceAxis(rows, yField, minSpan) : undefined;
  const yAxis = (
    <YAxis
      fontSize={11}
      tickFormatter={(v) =>
        axis ? Number(v).toFixed(axis.digits) : formatChartValue(v, valueFormat)
      }
      domain={axis?.domain}
      ticks={axis?.ticks}
      width={48}
    />
  );
  if (!colorBy) {
    return (
      <ResponsiveContainer width="100%" height="100%" initialDimension={CHART_INITIAL_DIMENSION}>
        <ReLineChart data={rows}>
          <CartesianGrid strokeDasharray="3 3" stroke="var(--row)" />
          <XAxis dataKey={xField} fontSize={11} tickFormatter={formatXTick} minTickGap={24} />
          {yAxis}
          <Tooltip labelFormatter={(v) => formatXTick(v as unknown)} formatter={(v) => fmtY(v)} />
          <Line type="monotone" dataKey={yField} stroke={colorFor(0)} strokeWidth={2} dot={false} />
        </ReLineChart>
      </ResponsiveContainer>
    );
  }
  const pivoted = pivotByColor(rows, xField, yField, colorBy);
  return (
    <ResponsiveContainer width="100%" height="100%" initialDimension={CHART_INITIAL_DIMENSION}>
      <ReLineChart data={pivoted.rows}>
        <CartesianGrid strokeDasharray="3 3" stroke="var(--row)" />
        <XAxis dataKey={xField} fontSize={11} tickFormatter={formatXTick} minTickGap={24} />
        {yAxis}
        <Tooltip labelFormatter={(v) => formatXTick(v as unknown)} formatter={(v) => fmtY(v)} />
        {pivoted.series.map((s, i) => (
          <Line
            key={s}
            type="monotone"
            dataKey={s}
            stroke={colorFor(i)}
            strokeWidth={2}
            dot={false}
          />
        ))}
      </ReLineChart>
    </ResponsiveContainer>
  );
}

function pivotByColor(
  rows: Array<Record<string, unknown>>,
  xField: string,
  yField: string,
  colorBy: string,
): { rows: Array<Record<string, unknown>>; series: string[] } {
  const totals = new Map<string, number>();
  const byX = new Map<unknown, Record<string, unknown>>();
  for (const r of rows) {
    const x = r[xField];
    const c = String(r[colorBy] ?? '(none)');
    const v = Number(r[yField]) || 0;
    totals.set(c, (totals.get(c) ?? 0) + v);
    const bucket = byX.get(x) ?? { [xField]: x };
    bucket[c] = (Number(bucket[c]) || 0) + v;
    byX.set(x, bucket);
  }
  const series = [...totals.keys()].sort((a, b) => (totals.get(b) ?? 0) - (totals.get(a) ?? 0));
  return { rows: Array.from(byX.values()), series };
}

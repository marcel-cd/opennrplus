// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { SensorReading } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { readingText } from './readings.js';

const r = (t: number | null, h: number | null) =>
  ({ temperatureC: t, humidityPct: h }) as SensorReading;

describe('the latest reading in one line', () => {
  it('temperature and humidity', () => {
    expect(readingText(r(25.16, 21.03))).toBe('25.2 °C · 21.0 %');
  });

  it('only what it has', () => {
    expect(readingText(r(22.18, null))).toBe('22.2 °C');
  });

  it('a node without sensors, or no reading: one dash', () => {
    expect(readingText(r(null, null))).toBe('—');
    expect(readingText(null)).toBe('—');
  });
});

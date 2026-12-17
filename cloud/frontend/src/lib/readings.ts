// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { SensorReading } from '@opennrplus/shared';

/**
 * A node's latest reading in one line: the values it has. A node without
 * sensors (a DK) reports none of them: "—", not a row of dashes.
 */
export function readingText(r: SensorReading | null | undefined): string {
  if (!r) return '—';
  const parts = [
    r.temperatureC != null ? `${r.temperatureC.toFixed(1)} °C` : null,
    r.humidityPct != null ? `${r.humidityPct.toFixed(1)} %` : null,
  ].filter((p): p is string => p != null);
  return parts.length ? parts.join(' · ') : '—';
}

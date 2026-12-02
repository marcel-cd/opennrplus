// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { SensorReading } from '@opennrplus/shared';
import { useMemo } from 'react';
import { useTranslation } from 'react-i18next';
import { useDeviceEvents, useDeviceReadings } from '../../hooks/api/device-data.js';
import { useFormatDate } from '../../lib/time-zone.js';
import { LineChart } from '../charts/LineChart.js';

const CHART_HEIGHT = 150;

function Stat({ label, value, unit }: { label: string; value: string; unit?: string }) {
  return (
    <div className="stat" style={{ padding: 12 }}>
      <div className="label">{label}</div>
      <div className="value" style={{ fontSize: 22 }}>
        {value}
        {unit && value !== '—' && <span className="unit">{unit}</span>}
      </div>
    </div>
  );
}

function ChartCard({
  title,
  rows,
  yField,
  unit,
  minSpan,
}: {
  title: string;
  rows: Array<Record<string, unknown>>;
  yField: string;
  unit: string;
  minSpan: number;
}) {
  const { t } = useTranslation();
  return (
    <div className="card" style={{ margin: '0 24px 16px' }}>
      <div className="card-header">
        <span className="card-title">{title}</span>
      </div>
      {rows.length === 0 ? (
        <div className="mono-tiny" style={{ padding: 16, color: 'var(--ink-3)' }}>
          {t('deviceDetail.noReadings')}
        </div>
      ) : (
        <div style={{ height: CHART_HEIGHT, padding: '12px 12px 4px 0' }}>
          <LineChart rows={rows} xField="ts" yField={yField} unit={unit} minSpan={minSpan} />
        </div>
      )}
    </div>
  );
}

const fixed = (v: number | null | undefined, digits: number) =>
  v == null ? '—' : v.toFixed(digits);

/**
 * A node's sensor data in the device inspector (plan 01 3.3, 5.3): the
 * latest report, the last 24 h of temperature, humidity and pressure, the
 * button and motion events. Follows the backend's `cache:invalidate`.
 */
export function DeviceSensors({ deviceId }: { deviceId: string }) {
  const { t } = useTranslation();
  const formatDate = useFormatDate();
  const readings = useDeviceReadings(deviceId);
  const events = useDeviceEvents(deviceId);
  const rows = readings.data ?? [];
  const last: SensorReading | undefined = rows[rows.length - 1];

  // Recharts takes plain rows; the X axis formats the ISO time.
  const chartRows = useMemo(
    () =>
      rows.map((r) => ({
        ts: new Date(r.ts).toISOString(),
        temperatureC: r.temperatureC,
        humidityPct: r.humidityPct,
        pressureHpa: r.pressureHpa,
      })),
    [rows],
  );

  return (
    <>
      <div style={{ padding: '16px 24px 0' }}>
        <div className="row between" style={{ marginBottom: 8 }}>
          <span className="mono-tiny">{t('deviceDetail.latest')}</span>
          <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
            {last ? formatDate(last.ts, { dateStyle: 'short', timeStyle: 'medium' }) : '—'}
          </span>
        </div>
        <div className="stat-grid" style={{ gridTemplateColumns: 'repeat(2, 1fr)', gap: 10 }}>
          <Stat
            label={t('deviceDetail.temperature')}
            value={fixed(last?.temperatureC, 1)}
            unit="°C"
          />
          <Stat label={t('deviceDetail.humidity')} value={fixed(last?.humidityPct, 1)} unit="%" />
          <Stat label={t('deviceDetail.pressure')} value={fixed(last?.pressureHpa, 1)} unit="hPa" />
          <Stat
            label={last?.charging ? t('deviceDetail.batteryCharging') : t('deviceDetail.battery')}
            value={last?.batteryMv == null ? '—' : (last.batteryMv / 1000).toFixed(2)}
            unit="V"
          />
        </div>
      </div>

      <div style={{ height: 16 }} />
      <ChartCard
        title={t('deviceDetail.temperature24h')}
        rows={chartRows}
        yField="temperatureC"
        minSpan={1}
        unit="°C"
      />
      <ChartCard
        title={t('deviceDetail.humidity24h')}
        rows={chartRows}
        yField="humidityPct"
        minSpan={4}
        unit="%"
      />
      <ChartCard
        title={t('deviceDetail.pressure24h')}
        rows={chartRows}
        yField="pressureHpa"
        minSpan={2}
        unit="hPa"
      />

      <div className="card" style={{ margin: '0 24px 20px' }}>
        <div className="card-header">
          <span className="card-title">{t('deviceDetail.events')}</span>
        </div>
        {(events.data ?? []).length === 0 ? (
          <div className="mono-tiny" style={{ padding: 16, color: 'var(--ink-3)' }}>
            {t('deviceDetail.noEvents')}
          </div>
        ) : (
          <table className="data-table">
            <tbody>
              {(events.data ?? []).slice(0, 20).map((e) => (
                <tr key={`${new Date(e.ts).getTime()}-${e.kind}`}>
                  <td className="mono" style={{ color: 'var(--ink-3)', width: 150 }}>
                    {formatDate(e.ts, { dateStyle: 'short', timeStyle: 'medium' })}
                  </td>
                  <td>
                    <span className={`chip ${e.kind === 'button' ? 'accent' : ''}`}>
                      {t(`deviceDetail.event.${e.kind}`)}
                    </span>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </div>
    </>
  );
}

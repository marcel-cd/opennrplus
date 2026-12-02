// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { type Device, hwModelLabel } from '@opennrplus/shared';
import { useMemo, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { DeviceInspector } from '../components/device/DeviceInspector.js';
import { BatteryMeter, formatDbm, SignalMeter } from '../components/shell/DeviceMeters.js';
import { IconSearch } from '../components/shell/Icons.js';
import { useDevices } from '../hooks/api/devices.js';
import { formatAgo, useFormatDate } from '../lib/time-zone.js';

/**
 * The nodes that joined, through a gateway's join server: a list on the
 * left, the selected node in the inspector on the right (its sensor data,
 * its LED, plan 3.3 / 5.3). Rows appear once a gateway reports the join
 * (plan 3.4b) and follow the reports in realtime.
 */
export function DevicesPage() {
  const { t } = useTranslation();
  const devices = useDevices();
  const [q, setQ] = useState('');
  const [selectedId, setSelectedId] = useState<string | null>(null);

  const list = useMemo(() => {
    const all = devices.data ?? [];
    const ql = q.trim().toLowerCase();
    if (!ql) return all;
    return all.filter(
      (d) => d.code.toLowerCase().includes(ql) || (d.name ?? '').toLowerCase().includes(ql),
    );
  }, [devices.data, q]);
  const selected = (devices.data ?? []).find((d) => d.id === selectedId) ?? null;

  return (
    <div className="content" style={{ padding: 0, maxWidth: 'none' }}>
      <div
        style={{
          display: 'grid',
          gridTemplateColumns: selected ? '1fr 440px' : '1fr',
          height: 'calc(100vh - 48px)',
        }}
      >
        <div
          style={{
            display: 'flex',
            flexDirection: 'column',
            borderRight: selected ? '1px solid var(--line)' : 'none',
            minWidth: 0,
          }}
        >
          <div style={{ padding: '16px 20px', borderBottom: '1px solid var(--line)' }}>
            <div className="row between" style={{ marginBottom: 12, alignItems: 'flex-start' }}>
              <div>
                <h1 style={{ margin: 0, fontSize: 20, fontWeight: 600 }}>{t('devices.title')}</h1>
                <div className="mono-tiny" style={{ marginTop: 2 }}>
                  {t('devices.subtitle', { count: devices.data?.length ?? 0 })}
                </div>
              </div>
            </div>
            <div style={{ position: 'relative' }}>
              <div style={{ position: 'absolute', left: 10, top: 8, color: 'var(--ink-3)' }}>
                <IconSearch />
              </div>
              <input
                className="input mono"
                style={{ paddingLeft: 32, fontSize: 11, width: '100%' }}
                placeholder={t('devices.search')}
                value={q}
                onChange={(e) => setQ(e.target.value)}
              />
            </div>
          </div>

          <div style={{ overflow: 'auto', flex: 1 }}>
            {devices.isLoading && <div className="loading">{t('common.loading')}</div>}
            {!devices.isLoading && list.length === 0 && (
              <div
                className="mono-tiny"
                style={{ padding: 24, color: 'var(--ink-3)', textAlign: 'center' }}
              >
                {q ? t('devices.noMatch') : t('devices.empty')}
              </div>
            )}
            {list.length > 0 && (
              <table className="data-table" style={{ width: '100%' }}>
                <thead>
                  <tr>
                    <th>{t('devices.col.serial')}</th>
                    <th>{t('devices.col.name')}</th>
                    <th>{t('devices.col.hwModel')}</th>
                    <th>{t('devices.col.firmware')}</th>
                    <th>{t('devices.col.battery')}</th>
                    <th>{t('devices.col.signal')}</th>
                    <th>{t('devices.col.txPower')}</th>
                    <th>{t('devices.col.lastSeen')}</th>
                  </tr>
                </thead>
                <tbody>
                  {list.map((d) => (
                    <DeviceRow
                      key={d.id}
                      device={d}
                      selected={d.id === selectedId}
                      onSelect={() => setSelectedId(d.id === selectedId ? null : d.id)}
                    />
                  ))}
                </tbody>
              </table>
            )}
          </div>
        </div>

        {selected && <DeviceInspector device={selected} onClose={() => setSelectedId(null)} />}
      </div>
    </div>
  );
}

function DeviceRow({
  device: d,
  selected,
  onSelect,
}: {
  device: Device;
  selected: boolean;
  onSelect: () => void;
}) {
  const formatDate = useFormatDate();
  return (
    <tr className={selected ? 'selected' : undefined} onClick={onSelect}>
      <td className="mono" style={{ fontSize: 12 }}>
        {d.code}
      </td>
      <td>{d.name ?? <span style={{ color: 'var(--ink-4)' }}>—</span>}</td>
      <td className="mono-tiny">{hwModelLabel(d.hwModel)}</td>
      <td className="mono-tiny">{d.firmware}</td>
      <td>
        <BatteryMeter level={d.battery} />
      </td>
      <td>
        <SignalMeter level={d.signal} />
      </td>
      <td className="mono-tiny">
        {d.txPowerToParentDbm != null ? formatDbm(d.txPowerToParentDbm) : '—'}
      </td>
      <td className="mono-tiny" title={d.lastSeenAt ? formatDate(d.lastSeenAt) : undefined}>
        {formatAgo(d.lastSeenAt)}
      </td>
    </tr>
  );
}

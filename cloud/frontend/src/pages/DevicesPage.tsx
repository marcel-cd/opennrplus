// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { type Device, hwModelLabel } from '@opennrplus/shared';
import { useMemo, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useConfirm } from '../components/ConfirmProvider.js';
import { BatteryMeter, formatDbm, SignalMeter } from '../components/shell/DeviceMeters.js';
import { IconSearch, IconTrash } from '../components/shell/Icons.js';
import { useDeleteDevice, useDevices, useUpdateDevice } from '../hooks/api/devices.js';
import { formatAgo, useFormatDate } from '../lib/time-zone.js';

/**
 * The nodes that joined, through a gateway's join server. Rows appear once
 * a gateway reports the join (plan 3.4b) and follow the status reports in
 * realtime. Sensor values come with
 * task 3.3.
 */
export function DevicesPage() {
  const { t } = useTranslation();
  const devices = useDevices();
  const [q, setQ] = useState('');

  const list = useMemo(() => {
    const all = devices.data ?? [];
    const ql = q.trim().toLowerCase();
    if (!ql) return all;
    return all.filter(
      (d) => d.code.toLowerCase().includes(ql) || (d.name ?? '').toLowerCase().includes(ql),
    );
  }, [devices.data, q]);

  return (
    <div className="content">
      <header className="page-header">
        <div>
          <h1>{t('devices.title')}</h1>
          <div className="subtitle">
            {t('devices.subtitle', { count: devices.data?.length ?? 0 })}
          </div>
        </div>
        <div className="actions">
          <div style={{ position: 'relative', width: 280 }}>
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
      </header>

      <section className="card" style={{ padding: 0, overflow: 'hidden' }}>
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
                <th />
              </tr>
            </thead>
            <tbody>
              {list.map((d) => (
                <DeviceRow key={d.id} device={d} />
              ))}
            </tbody>
          </table>
        )}
      </section>
    </div>
  );
}

function DeviceRow({ device: d }: { device: Device }) {
  const { t } = useTranslation();
  const formatDate = useFormatDate();
  const update = useUpdateDevice();
  const del = useDeleteDevice();
  const confirm = useConfirm();
  const [editing, setEditing] = useState(false);
  const [name, setName] = useState(d.name ?? '');

  const save = async () => {
    await update.mutateAsync({ id: d.id, input: { name: name.trim() || null } });
    setEditing(false);
  };

  const onRelease = async () => {
    const ok = await confirm({
      title: t('devices.release.title'),
      message: t('devices.release.confirm', { code: d.code }),
      confirmLabel: t('devices.release.action'),
      danger: true,
    });
    if (ok) await del.mutateAsync(d.id);
  };

  const cell = { padding: '10px 14px' };
  return (
    <tr>
      <td className="mono" style={{ ...cell, fontSize: 12 }}>
        {d.code}
      </td>
      <td style={cell}>
        {editing ? (
          <form
            style={{ display: 'inline-flex', gap: 6 }}
            onSubmit={(e) => {
              e.preventDefault();
              void save();
            }}
          >
            <input
              className="input"
              autoFocus
              value={name}
              maxLength={120}
              onChange={(e) => setName(e.target.value)}
              style={{ fontSize: 12, padding: '4px 8px', minWidth: 160 }}
            />
            <button type="submit" className="btn primary sm" disabled={update.isPending}>
              {t('common.save')}
            </button>
            <button
              type="button"
              className="btn ghost sm"
              onClick={() => {
                setName(d.name ?? '');
                setEditing(false);
              }}
            >
              {t('common.cancel')}
            </button>
          </form>
        ) : (
          <button
            type="button"
            className="btn ghost sm"
            title={t('devices.rename')}
            onClick={() => {
              setName(d.name ?? '');
              setEditing(true);
            }}
          >
            {d.name ?? <span style={{ color: 'var(--ink-4)' }}>{t('devices.noName')}</span>}
          </button>
        )}
      </td>
      <td className="mono-tiny" style={cell}>
        {hwModelLabel(d.hwModel)}
      </td>
      <td className="mono-tiny" style={cell}>
        {d.firmware}
      </td>
      <td style={cell}>
        <BatteryMeter level={d.battery} />
      </td>
      <td style={cell}>
        <SignalMeter level={d.signal} />
      </td>
      <td className="mono-tiny" style={cell}>
        {d.txPowerToParentDbm != null ? formatDbm(d.txPowerToParentDbm) : '—'}
      </td>
      <td
        className="mono-tiny"
        style={cell}
        title={d.lastSeenAt ? formatDate(d.lastSeenAt) : undefined}
      >
        {formatAgo(d.lastSeenAt)}
      </td>
      <td style={{ ...cell, textAlign: 'right' }}>
        <button
          type="button"
          className="btn ghost sm"
          onClick={onRelease}
          disabled={del.isPending}
          title={t('devices.release.action')}
        >
          <IconTrash /> {t('devices.release.action')}
        </button>
      </td>
    </tr>
  );
}

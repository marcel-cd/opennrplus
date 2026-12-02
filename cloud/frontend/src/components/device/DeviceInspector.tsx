// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { type Device, hwModelLabel, type LedSetInput } from '@opennrplus/shared';
import { type ReactNode, useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useSetLed } from '../../hooks/api/device-data.js';
import { useDeleteDevice, useUpdateDevice } from '../../hooks/api/devices.js';
import { formatAgo } from '../../lib/time-zone.js';
import { useConfirm } from '../ConfirmProvider.js';
import { BatteryMeter, formatDbm, SignalMeter } from '../shell/DeviceMeters.js';
import { IconClose, IconCopy, IconTrash } from '../shell/Icons.js';
import { DeviceSensors } from './DeviceSensors.js';

const LEDS: Array<{ key: string; led: LedSetInput; swatch: string }> = [
  { key: 'off', led: { red: 0, green: 0, blue: 0 }, swatch: 'var(--paper-3)' },
  { key: 'red', led: { red: 255, green: 0, blue: 0 }, swatch: '#ef4444' },
  { key: 'green', led: { red: 0, green: 255, blue: 0 }, swatch: '#10b981' },
  { key: 'blue', led: { red: 0, green: 0, blue: 255 }, swatch: '#0ea5e9' },
  { key: 'white', led: { red: 255, green: 255, blue: 255 }, swatch: '#ffffff' },
];

function KV({ label, value, mono }: { label: string; value: ReactNode; mono?: boolean }) {
  return (
    <div
      className="row between"
      style={{ padding: '8px 0', borderBottom: '1px solid var(--line-soft)', alignItems: 'center' }}
    >
      <span className="mono-tiny">{label}</span>
      <span className={mono ? 'mono' : ''} style={{ fontSize: 12 }}>
        {value}
      </span>
    </div>
  );
}

/**
 * The right-hand panel of the devices page: one node — its name, its RGB
 * LED, its sensor data (DeviceSensors), its link, and the release.
 */
export function DeviceInspector({ device, onClose }: { device: Device; onClose: () => void }) {
  const { t } = useTranslation();
  const update = useUpdateDevice();
  const del = useDeleteDevice();
  const confirm = useConfirm();
  const setLed = useSetLed(device.id);
  const [nameDraft, setNameDraft] = useState(device.name ?? '');

  useEffect(() => setNameDraft(device.name ?? ''), [device.name]);

  const commitName = () => {
    const name = nameDraft.trim() || null;
    if (name !== device.name) update.mutate({ id: device.id, input: { name } });
  };

  const onRelease = async () => {
    const ok = await confirm({
      title: t('devices.release.title'),
      message: t('devices.release.confirm', { code: device.code }),
      confirmLabel: t('devices.release.action'),
      danger: true,
    });
    if (ok) {
      await del.mutateAsync(device.id);
      onClose();
    }
  };

  return (
    <div style={{ overflow: 'auto', background: 'var(--paper-2)' }}>
      <div
        style={{
          padding: '20px 24px',
          borderBottom: '1px solid var(--line)',
          background: 'var(--paper)',
        }}
      >
        <div className="row between">
          <span
            className="mono"
            style={{ fontSize: 10, color: 'var(--ink-3)', letterSpacing: '0.1em' }}
          >
            {t('devices.inspector.title')}
          </span>
          <div className="row" style={{ gap: 6 }}>
            <button
              type="button"
              className="btn sm"
              onClick={() => navigator.clipboard?.writeText(device.code)}
              title={t('devices.inspector.copyCode')}
            >
              <IconCopy />
            </button>
            <button
              type="button"
              className="btn sm ghost"
              onClick={onClose}
              title={t('devices.inspector.close')}
            >
              <IconClose />
            </button>
          </div>
        </div>

        <input
          value={nameDraft}
          placeholder={device.code}
          maxLength={120}
          onChange={(e) => setNameDraft(e.target.value)}
          onBlur={commitName}
          onKeyDown={(e) => {
            if (e.key === 'Enter') (e.target as HTMLInputElement).blur();
            if (e.key === 'Escape') setNameDraft(device.name ?? '');
          }}
          aria-label={t('devices.col.name')}
          style={{
            width: '100%',
            marginTop: 4,
            fontSize: 20,
            fontWeight: 600,
            background: 'transparent',
            border: 'none',
            padding: '2px 0',
            outline: 'none',
            color: 'var(--ink-0)',
          }}
        />
        <div className="mono-tiny" style={{ marginTop: 6 }}>
          {device.code} · {hwModelLabel(device.hwModel)} · {t('devices.inspector.lastSeen')}{' '}
          {formatAgo(device.lastSeenAt)}
        </div>

        <div style={{ marginTop: 14 }}>
          <div className="mono-tiny" style={{ marginBottom: 6 }}>
            {t('deviceDetail.led.title')}
          </div>
          <div className="row" style={{ gap: 6, flexWrap: 'wrap' }}>
            {LEDS.map((l) => (
              <button
                key={l.key}
                type="button"
                className="btn sm"
                disabled={setLed.isPending}
                onClick={() => setLed.mutate(l.led)}
              >
                <span
                  style={{
                    width: 10,
                    height: 10,
                    borderRadius: 2,
                    background: l.swatch,
                    border: '1px solid var(--line)',
                  }}
                />
                {t(`deviceDetail.led.${l.key}`)}
              </button>
            ))}
          </div>
          {(setLed.isSuccess || setLed.isError) && (
            <div
              className="mono-tiny"
              style={{ marginTop: 6, color: setLed.isError ? 'var(--err)' : 'var(--ink-3)' }}
            >
              {setLed.isError ? t('deviceDetail.led.failed') : t('deviceDetail.led.sent')}
            </div>
          )}
        </div>
      </div>

      <DeviceSensors deviceId={device.id} />

      <div style={{ padding: '0 24px 20px' }}>
        <KV label={t('devices.col.firmware')} value={device.firmware} mono />
        <KV label={t('devices.col.battery')} value={<BatteryMeter level={device.battery} />} />
        <KV label={t('devices.col.signal')} value={<SignalMeter level={device.signal} />} />
        <KV
          label={t('devices.col.txPower')}
          value={device.txPowerToParentDbm != null ? formatDbm(device.txPowerToParentDbm) : '—'}
          mono
        />
        <KV
          label={t('devices.inspector.keyIndex')}
          value={device.keyIndex == null ? '—' : String(device.keyIndex)}
          mono
        />
        <KV
          label={t('devices.inspector.pathLoss')}
          value={device.parentPathLossDb != null ? `${device.parentPathLossDb} dB` : '—'}
          mono
        />
        <div style={{ marginTop: 16 }}>
          <button
            type="button"
            className="btn sm"
            style={{ color: 'var(--err)' }}
            onClick={onRelease}
            disabled={del.isPending}
          >
            <IconTrash /> {t('devices.release.action')}
          </button>
        </div>
      </div>
    </div>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  CHANNEL_KEY,
  changeProblems,
  type NetworkConfigView,
  type NetworkSettingsView,
  REPORT_INTERVAL_KEY,
} from '@opennrplus/shared';
import { useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useChangeNetwork } from '../../hooks/api/network.js';

function hex32(n: number): string {
  return `0x${n.toString(16).padStart(8, '0')}`;
}

const text = (v: number | null) => (v == null ? '' : String(v));
const parse = (s: string) => (s.trim() === '' ? null : Number(s));

/**
 * The network's own values: channel and the nodes' report interval. Empty:
 * the gateways' settings file's (plan 4.10b); the safe ranges are theirs.
 */
export function NetworkCard({
  net,
  settings,
}: {
  net: NetworkConfigView;
  settings?: NetworkSettingsView;
}) {
  const { t } = useTranslation();
  const change = useChangeNetwork();
  const [channel, setChannel] = useState(text(net.channel));
  const [interval, setIntervalS] = useState(text(net.reportIntervalS));

  useEffect(() => {
    setChannel(text(net.channel));
    setIntervalS(text(net.reportIntervalS));
  }, [net.channel, net.reportIntervalS]);

  const ch = parse(channel);
  const iv = parse(interval);
  const fileChannel = settings?.keys.find((k) => k.name === CHANNEL_KEY);
  const fileInterval = settings?.app.find((k) => k.name === REPORT_INTERVAL_KEY);
  const dirty = ch !== net.channel || iv !== net.reportIntervalS;
  const problems = settings
    ? changeProblems(settings, { channel: ch, reportIntervalS: iv })
    : [t('network.settings.none')];
  const valid = !Number.isNaN(ch) && !Number.isNaN(iv) && problems.length === 0;

  return (
    <section className="card" style={{ padding: 20 }}>
      <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
        <span className="card-title">{t('network.net.title')}</span>
      </div>
      <form
        style={{
          display: 'grid',
          gridTemplateColumns: 'repeat(auto-fit, minmax(220px, 1fr))',
          gap: 14,
        }}
        onSubmit={(e) => {
          e.preventDefault();
          change.mutate({ channel: ch, reportIntervalS: iv });
        }}
      >
        <label className="field">
          <span className="label">{t('network.net.networkId')}</span>
          <input className="input mono" value={hex32(net.networkId)} disabled />
        </label>
        <label className="field">
          <span className="label">{t('network.net.joinKey')}</span>
          <input className="input mono" value={net.joinKeyFingerprint ?? '—'} disabled />
        </label>
        <label className="field">
          <span className="label">{t('network.net.channel')}</span>
          <input
            className="input mono"
            inputMode="numeric"
            value={channel}
            placeholder={fileChannel ? String(fileChannel.initial) : ''}
            onChange={(e) => setChannel(e.target.value)}
          />
          <span className="mono-tiny" style={{ marginTop: 4, color: 'var(--ink-3)' }}>
            {t('network.net.channelHint', { file: fileChannel?.initial ?? '—' })}
          </span>
        </label>
        <label className="field">
          <span className="label">{t('network.net.reportInterval')}</span>
          <input
            className="input mono"
            inputMode="numeric"
            value={interval}
            placeholder={fileInterval ? String(fileInterval.initial) : ''}
            onChange={(e) => setIntervalS(e.target.value)}
          />
          <span className="mono-tiny" style={{ marginTop: 4, color: 'var(--ink-3)' }}>
            {t('network.net.reportIntervalHint', {
              file: fileInterval?.initial ?? '—',
              min: fileInterval?.min ?? '—',
              max: fileInterval?.max ?? '—',
            })}
          </span>
        </label>
        <div className="row" style={{ gap: 10, alignItems: 'center' }}>
          <button
            className="btn primary"
            type="submit"
            disabled={!dirty || !valid || change.isPending}
          >
            {t('common.save')}
          </button>
          {dirty && problems.length > 0 && (
            <span className="mono-tiny" style={{ color: 'var(--err)' }}>
              {problems.join('; ')}
            </span>
          )}
          {change.isError && (
            <span className="mono-tiny" style={{ color: 'var(--err)' }}>
              {t('network.saveFailed')}
            </span>
          )}
        </div>
      </form>
    </section>
  );
}

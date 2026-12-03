// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NetworkConfigView } from '@opennrplus/shared';
import { useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { AirtimeCard } from '../components/network/AirtimeCard.js';
import { DiagnosticsCard } from '../components/network/DiagnosticsCard.js';
import { MacConfigCard } from '../components/network/MacConfigCard.js';
import { NetworkKeysCard } from '../components/network/NetworkKeysCard.js';
import { useChangeNetwork, useNetwork } from '../hooks/api/network.js';

function hex32(n: number): string {
  return `0x${n.toString(16).padStart(8, '0')}`;
}

/** The network's own values: channel and the nodes' report interval. */
function NetworkCard({ net }: { net: NetworkConfigView }) {
  const { t } = useTranslation();
  const change = useChangeNetwork();
  const [channel, setChannel] = useState(String(net.channel));
  const [interval, setIntervalS] = useState(String(net.reportIntervalS));

  useEffect(() => {
    setChannel(String(net.channel));
    setIntervalS(String(net.reportIntervalS));
  }, [net.channel, net.reportIntervalS]);

  const ch = Number(channel);
  const iv = Number(interval);
  const dirty = ch !== net.channel || iv !== net.reportIntervalS;
  const valid = Number.isInteger(ch) && ch >= 0 && Number.isInteger(iv) && iv >= 10 && iv <= 86400;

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
            onChange={(e) => setChannel(e.target.value)}
          />
          <span className="mono-tiny" style={{ marginTop: 4, color: 'var(--ink-3)' }}>
            {t('network.net.channelHint')}
          </span>
        </label>
        <label className="field">
          <span className="label">{t('network.net.reportInterval')}</span>
          <input
            className="input mono"
            inputMode="numeric"
            value={interval}
            onChange={(e) => setIntervalS(e.target.value)}
          />
          <span className="mono-tiny" style={{ marginTop: 4, color: 'var(--ink-3)' }}>
            {t('network.net.reportIntervalHint')}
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

/**
 * The network (plan 3.3, rule C2): its values, its MAC keys and their
 * rekey (5.5), the MAC configuration. Every save is a new configuration
 * version, to every gateway at once.
 */
export function NetworkPage() {
  const { t } = useTranslation();
  const net = useNetwork();

  return (
    <div className="content">
      <div className="page-header">
        <div>
          <h1>{t('network.title')}</h1>
          <div className="subtitle">
            {net.data
              ? t('network.subtitle', { id: hex32(net.data.networkId), version: net.data.version })
              : t('common.loading')}
          </div>
        </div>
      </div>
      {net.data && (
        <>
          <NetworkCard net={net.data} />
          <DiagnosticsCard />
          <NetworkKeysCard net={net.data} />
          <AirtimeCard net={net.data} />
          <MacConfigCard net={net.data} />
        </>
      )}
    </div>
  );
}

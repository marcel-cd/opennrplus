// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NetworkSettingsView } from '@opennrplus/shared';
import { useTranslation } from 'react-i18next';

/**
 * What the gateways were built with (plan 4.10b, doc/stack/settings.md):
 * their settings file and the network's fixed settings — what a running
 * network cannot change, so the cloud shows them and never sets them.
 */
export function SettingsCard({ settings }: { settings?: NetworkSettingsView }) {
  const { t } = useTranslation();
  const f = settings?.fixed;
  const rows: [string, string][] = f
    ? [
        [t('network.settings.mcs'), `MCS${f.mcs}`],
        [t('network.settings.partLen'), t('network.settings.subslots', { n: f.partLen })],
        [t('network.settings.door'), t('network.settings.subslots', { n: f.door })],
        [t('network.settings.security'), f.security === 1 ? 'mode 1' : 'none'],
        [t('network.settings.rxMaxLen'), t('network.settings.octets', { n: f.rxMaxLen })],
        [t('network.settings.sduMax'), t('network.settings.octets', { n: f.sduMax })],
        [t('network.settings.bufs'), `${f.txBufs} / ${f.rxBufs}`],
      ]
    : [];

  return (
    <section className="card" style={{ marginTop: 16 }}>
      <div className="card-header">
        <span className="card-title">{t('network.settings.title')}</span>
        <div style={{ flex: 1 }} />
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {t('network.settings.hint')}
        </span>
      </div>
      {!settings || settings.gateways.length === 0 ? (
        <div className="mono-tiny" style={{ padding: 14, color: 'var(--ink-3)' }}>
          {t('network.settings.none')}
        </div>
      ) : (
        <table className="data-table">
          <tbody>
            {settings.gateways.map((g) => (
              <tr key={g.code} style={{ cursor: 'default' }}>
                <td>{t('network.settings.file', { code: g.code })}</td>
                <td className="mono">
                  firmware/conf/{g.confName}.conf
                  {g.hostConfName !== g.confName ? ` · host ${g.hostConfName}` : ''}
                </td>
              </tr>
            ))}
            {rows.map(([label, value]) => (
              <tr key={label} style={{ cursor: 'default' }}>
                <td>{label}</td>
                <td className="mono">{value}</td>
              </tr>
            ))}
            {settings.mismatch.map((m) => (
              <tr key={m} style={{ cursor: 'default' }}>
                <td colSpan={2} className="mono-tiny" style={{ color: 'var(--err)' }}>
                  {m}
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </section>
  );
}

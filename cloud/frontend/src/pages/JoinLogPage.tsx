// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { JoinLogItem } from '@opennrplus/shared';
import { useTranslation } from 'react-i18next';
import { useJoinLog } from '../hooks/api/join-log.js';
import { formatAgo, useFormatDate } from '../lib/time-zone.js';

const cell = { padding: '10px 14px' } as const;
const HOWS = ['', 'local', 'remote', 'known'] as const;

function tone(e: JoinLogItem['event']): 'ok' | 'warn' | 'err' | 'idle' {
  if (e === 'admitted' || e === 'rejoined') return 'ok';
  if (e === 'pending') return 'warn';
  if (e === 'refused' || e === 'edhoc_failed') return 'err';
  return 'idle';
}

/**
 * What the gateways' join servers decided (doc/architecture.md J3), as they
 * reported it (plan 3.4b): admissions, refusals, failed EDHOC runs,
 * removals, pending nodes, the Local and Remote windows. Newest first;
 * read only.
 */
export function JoinLogPage() {
  const { t } = useTranslation();
  const formatDate = useFormatDate();
  const log = useJoinLog();
  const rows = log.data ?? [];

  const detail = (e: JoinLogItem): string => {
    if (e.event === 'admitted') return t(`joinLog.how.${HOWS[e.detail] || 'local'}`);
    if (e.event === 'refused') return e.reason ?? String(e.detail);
    const how = e.how ? `${t(`joinLog.how.${e.how}`)} · ` : '';
    if (e.event === 'window_open') {
      return (
        how + (e.detail < 0 ? t('joinLog.untilClosed') : t('joinLog.seconds', { s: e.detail }))
      );
    }
    if (e.event === 'window_closed') return how.replace(/ · $/, '');
    if (e.event === 'edhoc_failed') return String(e.detail);
    if (e.event === 'removed') return t(`joinLog.removedBy.${e.detail}`, { defaultValue: '' });
    return '';
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16, padding: 20 }}>
      <header style={{ display: 'flex', alignItems: 'baseline', gap: 12 }}>
        <h1 style={{ margin: 0, fontSize: 22, fontWeight: 600 }}>{t('joinLog.title')}</h1>
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {t('joinLog.subtitle')}
        </span>
      </header>

      <section className="card" style={{ padding: 0, overflow: 'hidden' }}>
        {log.isLoading && <div className="loading">{t('common.loading')}</div>}
        {!log.isLoading && rows.length === 0 && (
          <div
            className="mono-tiny"
            style={{ padding: 24, color: 'var(--ink-3)', textAlign: 'center' }}
          >
            {t('joinLog.empty')}
          </div>
        )}
        {rows.length > 0 && (
          <table className="data-table" style={{ width: '100%' }}>
            <thead>
              <tr>
                <th>{t('joinLog.col.time')}</th>
                <th>{t('joinLog.col.gateway')}</th>
                <th>{t('joinLog.col.event')}</th>
                <th>{t('joinLog.col.node')}</th>
                <th>{t('joinLog.col.detail')}</th>
              </tr>
            </thead>
            <tbody>
              {rows.map((e) => (
                <tr key={`${e.gatewayCode}-${e.seq}`}>
                  <td className="mono-tiny" style={cell} title={formatAgo(e.receivedAt)}>
                    {e.at ? formatDate(e.at) : t('joinLog.uptime', { s: e.t })}
                  </td>
                  <td className="mono-tiny" style={cell}>
                    {e.gatewayCode ?? '—'}
                  </td>
                  <td style={cell}>
                    <span
                      className="row"
                      style={{
                        gap: 6,
                        alignItems: 'center',
                        fontSize: 11,
                        textTransform: 'uppercase',
                      }}
                    >
                      <span className={`dot ${tone(e.event)}`} />
                      {t(`joinLog.event.${e.event}`)}
                    </span>
                  </td>
                  <td className="mono-tiny" style={{ ...cell, color: 'var(--ink-2)' }}>
                    {e.eui64 ?? '—'}
                  </td>
                  <td className="mono-tiny" style={cell}>
                    {detail(e)}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </section>
    </div>
  );
}

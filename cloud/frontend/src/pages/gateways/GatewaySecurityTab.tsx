// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { useTranslation } from 'react-i18next';
import { useGatewayAudit } from '../../hooks/api/gateways.js';
import { formatAgo, useFormatDate } from '../../lib/time-zone.js';

const EVENT_TONE: Record<string, 'ok' | 'warn' | 'err' | 'idle'> = {
  claimed: 'idle',
  enrolled: 'ok',
  connected: 'ok',
  disconnected: 'warn',
  online: 'ok',
  offline: 'warn',
  boot: 'warn',
  ota_progress: 'idle',
  error: 'err',
  spoof_attempt: 'err',
  released: 'warn',
  revoked: 'err',
  cert_renewed: 'ok',
  ota_verify_failed: 'err',
  // Wrong firmware flashed (reported hw_model differs from the registered one).
  hw_model_mismatch: 'err',
  node_released: 'warn',
  node_unprovision_sent: 'idle',
  node_unprovision_acked: 'ok',
  node_unprovision_rejected: 'err',
};

export function GatewaySecurityTab({ gateway }: { gateway: Gateway }) {
  const { t } = useTranslation();
  const formatDate = useFormatDate();
  const audit = useGatewayAudit(gateway.id);

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16 }}>
      <section className="card" style={{ padding: 20 }}>
        <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
          <span className="card-title">{t('gateways.security.identity')}</span>
        </div>
        <div
          style={{
            display: 'grid',
            gridTemplateColumns: 'repeat(auto-fill, minmax(240px, 1fr))',
            gap: 14,
          }}
        >
          <KV label={t('gateways.security.status')} value={renderStatus(gateway.status, t)} />
          <KV label={t('gateways.security.serial')} value={gateway.serial ?? '—'} mono />
          <KV
            label={t('gateways.security.fingerprint')}
            value={
              gateway.certFingerprint
                ? `${gateway.certFingerprint.slice(0, 16)}…${gateway.certFingerprint.slice(-8)}`
                : '—'
            }
            mono
          />
          <KV label={t('gateways.security.certSerial')} value={gateway.certSerial ?? '—'} mono />
          <KV
            label={t('gateways.security.certExpires')}
            value={gateway.certExpiresAt ? formatDate(gateway.certExpiresAt) : '—'}
          />
          <KV
            label={t('gateways.security.claimedAt')}
            value={gateway.claimedAt ? formatDate(gateway.claimedAt) : '—'}
          />
          <KV
            label={t('gateways.security.enrolledAt')}
            value={gateway.enrolledAt ? formatDate(gateway.enrolledAt) : '—'}
          />
        </div>
      </section>

      <section className="card" style={{ padding: 20 }}>
        <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
          <span className="card-title">{t('gateways.security.auditLog')}</span>
        </div>
        {audit.isLoading && <div className="loading">{t('common.loading')}</div>}
        {audit.data && audit.data.length === 0 && (
          <div className="mono-tiny" style={{ color: 'var(--ink-3)', padding: '12px 0' }}>
            {t('gateways.security.noAudit')}
          </div>
        )}
        {audit.data && audit.data.length > 0 && (
          <table className="data-table" style={{ width: '100%' }}>
            <thead>
              <tr>
                <th style={{ width: 24 }} />
                <th>{t('gateways.security.event')}</th>
                <th>{t('gateways.security.detail')}</th>
                <th>{t('gateways.security.when')}</th>
              </tr>
            </thead>
            <tbody>
              {audit.data.map((row) => {
                const tone = EVENT_TONE[row.event] ?? 'idle';
                const detail = Object.entries(row.detail ?? {})
                  .map(([k, v]) => `${k}=${typeof v === 'string' ? v : JSON.stringify(v)}`)
                  .join(' · ');
                return (
                  <tr key={row.id}>
                    <td style={{ padding: '8px 10px' }}>
                      <span className={`dot ${tone}`} />
                    </td>
                    <td className="mono" style={{ padding: '8px 10px', fontSize: 11 }}>
                      {row.event}
                    </td>
                    <td
                      className="mono-tiny"
                      style={{ padding: '8px 10px', color: 'var(--ink-3)' }}
                    >
                      {detail || '—'}
                    </td>
                    <td className="mono-tiny" style={{ padding: '8px 10px' }}>
                      {formatAgo(row.ts)}
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        )}
      </section>
    </div>
  );
}

function renderStatus(
  status: Gateway['status'],
  t: ReturnType<typeof useTranslation>['t'],
): React.ReactNode {
  const tone =
    status === 'active' ? 'ok' : status === 'revoked' || status === 'expired' ? 'err' : 'warn';
  return (
    <span className="row" style={{ gap: 6, alignItems: 'center' }}>
      <span className={`dot ${tone}`} />
      <span style={{ textTransform: 'uppercase', letterSpacing: '0.04em' }}>
        {t(`gateways.security.statusValue.${status}`)}
      </span>
    </span>
  );
}

function KV({ label, value, mono }: { label: string; value: React.ReactNode; mono?: boolean }) {
  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 4 }}>
      <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
        {label}
      </span>
      <span
        style={{
          fontSize: mono ? 12 : 14,
          fontFamily: mono ? 'var(--mono)' : undefined,
          fontWeight: 500,
          wordBreak: 'break-all',
        }}
      >
        {value}
      </span>
    </div>
  );
}

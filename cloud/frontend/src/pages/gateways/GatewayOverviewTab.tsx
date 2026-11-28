// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { GATEWAY_ONLINE_THRESHOLD_MS, type Gateway, type GatewayAudit } from '@opennrplus/shared';
import { useMemo } from 'react';
import { useTranslation } from 'react-i18next';
import { useGatewayAudit } from '../../hooks/api/gateways.js';
import { formatAgo } from '../../lib/time-zone.js';

function formatUptime(sec: number | null | undefined): string {
  if (sec == null) return '—';
  const d = Math.floor(sec / 86400);
  const h = Math.floor((sec % 86400) / 3600);
  const m = Math.floor((sec % 3600) / 60);
  if (d > 0) return `${d}d ${h}h`;
  if (h > 0) return `${h}h ${m}m`;
  return `${m}m`;
}

// Liveness and lifecycle rows for the Overview; identity events (claimed,
// enrolled, spoof_attempt, …) are on the Security tab.
const OVERVIEW_AUDIT_EVENTS = new Set<GatewayAudit['event']>([
  'online',
  'offline',
  'boot',
  'ota_progress',
  'error',
]);

const AUDIT_TONE: Partial<Record<GatewayAudit['event'], 'ok' | 'warn' | 'err' | 'idle'>> = {
  online: 'ok',
  offline: 'err',
  boot: 'warn',
  ota_progress: 'idle',
  error: 'err',
};

interface ActivityRow {
  id: string;
  ts: Date;
  label: string;
  detail: string;
  tone: 'ok' | 'warn' | 'err' | 'idle';
}

export function GatewayOverviewTab({ gateway }: { gateway: Gateway }) {
  const { t } = useTranslation();
  const audit = useGatewayAudit(gateway.id);

  // Same threshold as the backend's offline sweep (@opennrplus/shared).
  const online =
    gateway.lastSeenAt != null &&
    Date.now() - new Date(gateway.lastSeenAt).getTime() < GATEWAY_ONLINE_THRESHOLD_MS;

  const tone = !gateway.lastSeenAt ? 'idle' : online ? 'ok' : 'err';
  const statusLabel = !gateway.lastSeenAt
    ? t('gateways.neverSeen')
    : online
      ? t('gateways.online')
      : t('gateways.offline');

  const activity = useMemo<ActivityRow[]>(
    () =>
      (audit.data ?? [])
        .filter((a) => OVERVIEW_AUDIT_EVENTS.has(a.event))
        .map((a) => ({
          id: a.id,
          ts: new Date(a.ts),
          label: t(`gateways.overview.activity.${a.event}`),
          detail: auditDetail(a, t),
          tone: AUDIT_TONE[a.event] ?? ('idle' as const),
        }))
        .sort((x, y) => y.ts.getTime() - x.ts.getTime())
        .slice(0, 200),
    [audit.data, t],
  );

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16 }}>
      {!gateway.lastSeenAt && (
        <section
          className="card"
          style={{
            padding: 16,
            background: 'color-mix(in oklch, var(--warn) 12%, var(--paper))',
            borderColor: 'color-mix(in oklch, var(--warn) 30%, var(--line))',
          }}
        >
          <div className="mono-tiny" style={{ color: 'var(--ink-2)', lineHeight: 1.5 }}>
            {t('gateways.overview.noStatus')}
          </div>
        </section>
      )}

      <section className="card" style={{ padding: 20 }}>
        <div
          style={{
            display: 'grid',
            gridTemplateColumns: 'repeat(auto-fill, minmax(180px, 1fr))',
            gap: 14,
          }}
        >
          <KV
            label={t('gateways.overview.status')}
            value={
              <span className="row" style={{ gap: 6, alignItems: 'center' }}>
                <span className={`dot ${tone}`} />
                <span style={{ textTransform: 'uppercase', letterSpacing: '0.04em' }}>
                  {statusLabel}
                </span>
              </span>
            }
          />
          <KV label={t('gateways.overview.code')} value={gateway.code} mono />
          <KV label={t('gateways.overview.lastSeen')} value={formatAgo(gateway.lastSeenAt)} />
          <KV label={t('gateways.overview.firmware')} value={gateway.firmware ?? '—'} mono />
          <KV label={t('gateways.overview.uptime')} value={formatUptime(gateway.uptimeSec)} mono />
          <KV label={t('gateways.overview.nodes')} value={gateway.nodeCount ?? '—'} mono />
          <KV label={t('gateways.overview.depth')} value={gateway.meshDepth ?? '—'} mono />
          <KV label={t('gateways.overview.region')} value={gateway.region ?? '—'} />
        </div>
      </section>

      <section className="card" style={{ padding: 20 }}>
        <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
          <span className="card-title">{t('gateways.overview.activity.title')}</span>
        </div>
        {audit.isLoading && <div className="loading">{t('common.loading')}</div>}
        {!audit.isLoading && activity.length === 0 && (
          <div className="mono-tiny" style={{ color: 'var(--ink-3)', padding: '12px 0' }}>
            {t('gateways.overview.activity.empty')}
          </div>
        )}
        {activity.length > 0 && (
          <table className="data-table" style={{ width: '100%' }}>
            <thead>
              <tr>
                <th style={{ width: 24 }} />
                <th>{t('gateways.overview.activity.colEvent')}</th>
                <th>{t('gateways.overview.activity.colDetail')}</th>
                <th>{t('gateways.overview.activity.colWhen')}</th>
              </tr>
            </thead>
            <tbody>
              {activity.map((row) => (
                <tr key={row.id}>
                  <td style={{ padding: '8px 10px' }}>
                    <span className={`dot ${row.tone}`} />
                  </td>
                  <td className="mono" style={{ padding: '8px 10px', fontSize: 11 }}>
                    {row.label}
                  </td>
                  <td className="mono-tiny" style={{ padding: '8px 10px', color: 'var(--ink-3)' }}>
                    {row.detail || '—'}
                  </td>
                  <td className="mono-tiny" style={{ padding: '8px 10px' }}>
                    {formatAgo(row.ts)}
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

function auditDetail(a: GatewayAudit, t: ReturnType<typeof useTranslation>['t']): string {
  const d = unwrapRawHex(a.detail ?? {});
  if (a.event === 'online') {
    if (typeof d.gapMs === 'number') {
      const sec = Math.round(d.gapMs / 1000);
      return t('gateways.overview.activity.gapAfter', { seconds: sec });
    }
    if (d.firstSeen) return t('gateways.overview.activity.firstSeen');
    return '';
  }
  if (a.event === 'offline' && typeof d.lastSeenAt === 'string') {
    return t('gateways.overview.activity.staleSince', {
      when: formatAgo(d.lastSeenAt),
    });
  }
  // Compact k=v for boot / ota_progress / error; `ts` is in the When column.
  return Object.entries(d)
    .filter(([k, v]) => k !== 'ts' && v != null)
    .map(([k, v]) => `${k}=${typeof v === 'string' ? v : JSON.stringify(v)}`)
    .join(' · ');
}

// A gateway-event payload that wasn't UTF-8 JSON when it arrived is stored
// as `{ rawHex }`; show it decoded when it turns out to be JSON after all.
function unwrapRawHex(detail: Record<string, unknown>): Record<string, unknown> {
  const hex = detail.rawHex;
  if (typeof hex !== 'string' || hex.length === 0 || hex.length % 2 !== 0) return detail;
  if (!/^[0-9a-fA-F]+$/.test(hex)) return detail;
  try {
    const bytes = new Uint8Array(hex.length / 2);
    for (let i = 0; i < bytes.length; i++) {
      bytes[i] = Number.parseInt(hex.slice(i * 2, i * 2 + 2), 16);
    }
    const text = new TextDecoder('utf-8', { fatal: true }).decode(bytes);
    const parsed: unknown = JSON.parse(text);
    if (parsed !== null && typeof parsed === 'object' && !Array.isArray(parsed)) {
      const { rawHex: _stripped, ...rest } = detail;
      return { ...rest, ...(parsed as Record<string, unknown>) };
    }
  } catch {
    // Not UTF-8 JSON — leave the rawHex as-is for triage.
  }
  return detail;
}

function KV({ label, value, mono }: { label: string; value: React.ReactNode; mono?: boolean }) {
  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 4 }}>
      <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
        {label}
      </span>
      <span
        style={{
          fontSize: mono ? 13 : 14,
          fontFamily: mono ? 'var(--mono)' : undefined,
          fontWeight: 500,
        }}
      >
        {value}
      </span>
    </div>
  );
}

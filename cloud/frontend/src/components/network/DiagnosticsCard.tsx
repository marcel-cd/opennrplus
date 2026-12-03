// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import {
  diagnosticsExportUrl,
  useDiagnostics,
  useStartDiagnostics,
} from '../../hooks/api/diagnostics.js';

const DURATIONS = [600, 1800, 3600, 6 * 3600, 24 * 3600];
const INTERVALS = [10, 30, 60, 300];

function span(s: number): string {
  return s >= 3600 ? `${s / 3600} h` : s >= 60 ? `${s / 60} min` : `${s} s`;
}

/**
 * Diagnostics on command (plan 6.2): every gateway and node of the network
 * sends all it has every interval until the time is up; here the start and
 * stop, what came in, and the download as JSON. The full view with 6.3.
 */
export function DiagnosticsCard() {
  const { t } = useTranslation();
  const diag = useDiagnostics();
  const start = useStartDiagnostics();
  const [seconds, setSeconds] = useState(1800);
  const [intervalS, setIntervalS] = useState(60);
  const st = diag.data;
  const day = new Date(Date.now() - 24 * 3600 * 1000);
  const week = new Date(Date.now() - (st?.keepDays ?? 7) * 24 * 3600 * 1000);

  return (
    <section className="card" style={{ marginTop: 16, padding: 20 }}>
      <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
        <span className="card-title">{t('network.diag.title')}</span>
        <div style={{ flex: 1 }} />
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {t('network.diag.hint', { days: st?.keepDays ?? 7 })}
        </span>
      </div>
      {st?.active ? (
        <div className="row" style={{ gap: 12, alignItems: 'center', flexWrap: 'wrap' }}>
          <span className="mono" style={{ fontSize: 13 }}>
            {t('network.diag.on', {
              until: st.until ? new Date(st.until).toLocaleTimeString() : '—',
              every: span(st.intervalS ?? 0),
            })}
          </span>
          <span className="mono-tiny" style={{ color: 'var(--ink-2)' }}>
            {t('network.diag.received', {
              node: st.sections.node,
              radio: st.sections.radio,
              host: st.sections.host,
              devices: st.devices,
            })}
          </span>
          <button
            type="button"
            className="btn ghost"
            disabled={start.isPending}
            onClick={() => start.mutate({ seconds: 0, intervalS: st.intervalS ?? 60 })}
          >
            {t('network.diag.stop')}
          </button>
        </div>
      ) : (
        <div className="row" style={{ gap: 10, alignItems: 'center', flexWrap: 'wrap' }}>
          <label className="field" style={{ minWidth: 140 }}>
            <span className="label">{t('network.diag.duration')}</span>
            <select
              className="input"
              value={seconds}
              onChange={(e) => setSeconds(Number(e.target.value))}
            >
              {DURATIONS.map((d) => (
                <option key={d} value={d}>
                  {span(d)}
                </option>
              ))}
            </select>
          </label>
          <label className="field" style={{ minWidth: 140 }}>
            <span className="label">{t('network.diag.interval')}</span>
            <select
              className="input"
              value={intervalS}
              onChange={(e) => setIntervalS(Number(e.target.value))}
            >
              {INTERVALS.map((i) => (
                <option key={i} value={i}>
                  {span(i)}
                </option>
              ))}
            </select>
          </label>
          <button
            type="button"
            className="btn primary"
            style={{ alignSelf: 'flex-end' }}
            disabled={start.isPending}
            onClick={() => start.mutate({ seconds, intervalS })}
          >
            {t('network.diag.start')}
          </button>
        </div>
      )}
      <div className="row" style={{ gap: 10, marginTop: 14, flexWrap: 'wrap' }}>
        <span className="mono-tiny" style={{ color: 'var(--ink-3)', alignSelf: 'center' }}>
          {t('network.diag.download')}
        </span>
        {st?.startedAt && (
          <a className="btn ghost" href={diagnosticsExportUrl(new Date(st.startedAt))} download>
            {t('network.diag.window')}
          </a>
        )}
        <a className="btn ghost" href={diagnosticsExportUrl(day)} download>
          {t('network.diag.day')}
        </a>
        <a className="btn ghost" href={diagnosticsExportUrl(week)} download>
          {t('network.diag.week', { days: st?.keepDays ?? 7 })}
        </a>
      </div>
      {start.isError && (
        <p className="mono-tiny" style={{ color: 'var(--err)', marginTop: 8 }}>
          {t('network.saveFailed')}
        </p>
      )}
    </section>
  );
}

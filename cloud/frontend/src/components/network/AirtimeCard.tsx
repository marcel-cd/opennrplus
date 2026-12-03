// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  AIRTIME_FIELDS,
  type AirtimePolicyView,
  airtimeValue,
  type NetworkConfigView,
  type NetworkSettingsView,
  settingProblem,
} from '@opennrplus/shared';
import { useEffect, useMemo, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useAirtimePolicies, useChangeNetwork } from '../../hooks/api/network.js';

type Draft = Record<string, string>;

const isAirtimeKey = (k: string) => k.startsWith('airtime.');

function draftOf(mac: Record<string, number>): Draft {
  const d: Draft = {};
  for (const [k, v] of Object.entries(mac)) if (isAirtimeKey(k)) d[k] = String(v);
  return d;
}

/** What the firmware gives the link, in a few words. */
function summary(p: AirtimePolicyView, t: (k: string, o?: Record<string, unknown>) => string) {
  const parts =
    p.repetition === 0
      ? [t('network.airtime.raOnly')]
      : [
          t('network.airtime.every', { n: p.repetition }),
          ...(p.listenEvery > 1 ? [t('network.airtime.listenEvery', { n: p.listenEvery })] : []),
        ];
  parts.push(t('network.airtime.length', { n: p.length }));
  if (p.alwaysListen) parts.push(t('network.airtime.alwaysListen'));
  return parts.join(', ');
}

/**
 * The airtime policies (plan 4.7, doc/architecture.md "Airtime rules"):
 * code in the gateways' radio firmware, as they report it, and here
 * their tunable fields — the `airtime.<policy>.<field>` keys, empty for
 * the firmware's value. Which node gets which policy is the firmware's
 * choice. One save is one new configuration version; a node gets a
 * change when it associates again. Keys of a policy no gateway reports
 * are listed to be cleared.
 */
export function AirtimeCard({
  net,
  settings,
}: {
  net: NetworkConfigView;
  settings?: NetworkSettingsView;
}) {
  const { t } = useTranslation();
  const change = useChangeNetwork();
  const policies = useAirtimePolicies();
  const [draft, setDraft] = useState<Draft>(() => draftOf(net.mac));

  useEffect(() => setDraft(draftOf(net.mac)), [net.mac]);

  const list = policies.data ?? [];
  const reported = useMemo(
    () =>
      new Set(
        list.flatMap((p) =>
          AIRTIME_FIELDS.filter((f) => p.tunable & f.bit).map(
            (f) => `airtime.${p.name}.${f.field}`,
          ),
        ),
      ),
    [list],
  );
  const stale = Object.keys(draft)
    .filter((k) => !reported.has(k))
    .sort();
  const diff = useMemo(() => {
    const out: Record<string, number | null> = {};
    const keys = new Set([...Object.keys(draft), ...Object.keys(draftOf(net.mac))]);
    for (const k of keys) {
      const was = net.mac[k] == null ? '' : String(net.mac[k]);
      const now = (draft[k] ?? '').trim();
      if (now !== was) out[k] = now === '' ? null : Number(now);
    }
    return out;
  }, [draft, net.mac]);
  // The safe ranges come with the gateways' settings (plan 4.10b).
  const keyOf = (k: string) => settings?.keys.find((x) => x.name === k);
  const invalid = Object.entries(diff).some(([k, v]) => {
    if (v == null) return false;
    const key = keyOf(k);
    return !Number.isInteger(v) || (key != null && settingProblem(key, v) != null);
  });
  const count = Object.keys(diff).length;
  const set = (k: string, v: string) => setDraft((d) => ({ ...d, [k]: v }));

  const row = (k: string, def: string, range: string) => (
    <tr key={k} style={{ cursor: 'default' }}>
      <td className="mono" style={{ fontSize: 12 }}>
        {k}
      </td>
      <td className="mono-tiny">{def}</td>
      <td className="mono-tiny">{range}</td>
      <td>
        <input
          className="input mono"
          inputMode="numeric"
          value={draft[k] ?? ''}
          placeholder={def}
          onChange={(e) => set(k, e.target.value)}
          style={{ fontSize: 12, padding: '3px 6px', width: 120 }}
          aria-label={k}
        />
      </td>
    </tr>
  );
  const heading = (key: string, text: string, sub?: string) => (
    <tr key={key} style={{ cursor: 'default' }}>
      <td colSpan={4} style={{ paddingTop: 14 }}>
        <span className="mono-tiny" style={{ color: 'var(--ink-2)' }}>
          {text}
        </span>
        {sub && (
          <span className="mono-tiny" style={{ color: 'var(--ink-3)', marginLeft: 8 }}>
            {sub}
          </span>
        )}
      </td>
    </tr>
  );

  return (
    <section className="card" style={{ marginTop: 16 }}>
      <div className="card-header">
        <span className="card-title">{t('network.airtime.title')}</span>
        <div style={{ flex: 1 }} />
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {t('network.airtime.hint')}
        </span>
      </div>
      {list.length === 0 && !policies.isLoading && (
        <p className="mono-tiny" style={{ padding: '12px 14px', color: 'var(--ink-3)' }}>
          {t('network.airtime.none')}
        </p>
      )}
      <table className="data-table">
        <thead>
          <tr>
            <th>{t('network.mac.key')}</th>
            <th style={{ width: 120 }}>{t('network.airtime.firmware')}</th>
            <th style={{ width: 100 }}>{t('network.airtime.range')}</th>
            <th style={{ width: 160 }}>{t('network.mac.value')}</th>
          </tr>
        </thead>
        <tbody>
          {list.map((p) => [
            heading(
              p.name,
              `${p.label} · ${p.name}`,
              `${summary(p, t)} · ${p.gateways.join(', ')}`,
            ),
            ...AIRTIME_FIELDS.filter((f) => p.tunable & f.bit).map((f) =>
              row(
                `airtime.${p.name}.${f.field}`,
                String(airtimeValue(p, f.field)),
                (() => {
                  const key = keyOf(`airtime.${p.name}.${f.field}`);
                  return key ? `${key.min}–${key.max}` : '—';
                })(),
              ),
            ),
          ])}
          {stale.length > 0 && heading('stale', t('network.airtime.unreported'))}
          {stale.map((k) => row(k, '—', '—'))}
        </tbody>
      </table>
      <div className="row" style={{ gap: 10, padding: 14, alignItems: 'center' }}>
        <button
          type="button"
          className="btn primary"
          disabled={count === 0 || invalid || change.isPending}
          onClick={() => change.mutate({ mac: diff })}
        >
          {t('network.mac.save', { count })}
        </button>
        <button
          type="button"
          className="btn ghost"
          disabled={count === 0}
          onClick={() => setDraft(draftOf(net.mac))}
        >
          {t('common.cancel')}
        </button>
        {change.isError && (
          <span className="mono-tiny" style={{ color: 'var(--err)' }}>
            {t('network.saveFailed')}
          </span>
        )}
      </div>
    </section>
  );
}

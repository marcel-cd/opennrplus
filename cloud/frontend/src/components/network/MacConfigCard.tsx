// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  CHANNEL_KEY,
  type NetworkConfigView,
  type NetworkSettingsView,
  type SettingKey,
  settingProblem,
} from '@opennrplus/shared';
import { useEffect, useMemo, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useChangeNetwork } from '../../hooks/api/network.js';

type Draft = Record<string, string>;

/** The keys of this card: not the airtime policies' (AirtimeCard), not the channel (NetworkCard). */
function ours(keys: SettingKey[]): SettingKey[] {
  return keys.filter((k) => !k.name.startsWith('airtime.') && k.name !== CHANNEL_KEY);
}

function draftOf(keys: SettingKey[], mac: Record<string, number>): Draft {
  const d: Draft = {};
  for (const k of keys) d[k.name] = mac[k.name] == null ? '' : String(mac[k.name]);
  return d;
}

function range(k: SettingKey): string {
  return k.allowed.length > 0 ? k.allowed.join(', ') : `${k.min}–${k.max}`;
}

/**
 * The MAC configuration keys (rule C2, doc/stack/mac.md): which exist,
 * the settings file's value, the running one and the safe range come from
 * the gateways (plan 4.10b, the cloud keeps no copy); the value set, empty
 * for the file's. Grouped by the part of the name before the dot. One
 * save, one new configuration version to every gateway.
 */
export function MacConfigCard({
  net,
  settings,
}: {
  net: NetworkConfigView;
  settings?: NetworkSettingsView;
}) {
  const { t } = useTranslation();
  const change = useChangeNetwork();
  const keys = useMemo(() => ours(settings?.keys ?? []), [settings]);
  const [draft, setDraft] = useState<Draft>(() => draftOf(keys, net.mac));

  useEffect(() => setDraft(draftOf(keys, net.mac)), [keys, net.mac]);

  const groups = useMemo(() => {
    const m = new Map<string, SettingKey[]>();
    for (const k of keys) {
      const g = k.name.split('.')[0] ?? k.name;
      m.set(g, [...(m.get(g) ?? []), k]);
    }
    return [...m.entries()];
  }, [keys]);

  const diff = useMemo(() => {
    const out: Record<string, number | null> = {};
    for (const k of keys) {
      const was = net.mac[k.name] == null ? '' : String(net.mac[k.name]);
      const now = (draft[k.name] ?? '').trim();
      if (now !== was) out[k.name] = now === '' ? null : Number(now);
    }
    return out;
  }, [draft, keys, net.mac]);
  const problems = keys
    .map((k) => (diff[k.name] == null ? null : settingProblem(k, diff[k.name] as number)))
    .filter((p): p is string => p != null);
  const count = Object.keys(diff).length;

  return (
    <section className="card" style={{ marginTop: 16 }}>
      <div className="card-header">
        <span className="card-title">{t('network.mac.title')}</span>
        <div style={{ flex: 1 }} />
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {settings && settings.gateways.length > 0
            ? t('network.mac.hint')
            : t('network.settings.none')}
        </span>
      </div>
      <table className="data-table">
        <thead>
          <tr>
            <th>{t('network.mac.key')}</th>
            <th style={{ width: 90 }}>{t('network.mac.file')}</th>
            <th style={{ width: 90 }}>{t('network.mac.running')}</th>
            <th style={{ width: 150 }}>{t('network.mac.range')}</th>
            <th style={{ width: 140 }}>{t('network.mac.value')}</th>
          </tr>
        </thead>
        <tbody>
          {groups.map(([g, list]) => [
            <tr key={g} style={{ cursor: 'default' }}>
              <td
                colSpan={5}
                className="mono-tiny"
                style={{ paddingTop: 14, color: 'var(--ink-3)' }}
              >
                {g.toUpperCase()}
              </td>
            </tr>,
            ...list.map((k) => (
              <tr key={k.name} style={{ cursor: 'default' }}>
                <td className="mono" style={{ fontSize: 12 }}>
                  {k.name}
                </td>
                <td className="mono-tiny">{k.initial}</td>
                <td className="mono-tiny">{k.value}</td>
                <td className="mono-tiny" style={{ whiteSpace: 'normal' }}>
                  {range(k)}
                </td>
                <td>
                  <input
                    className="input mono"
                    inputMode="numeric"
                    value={draft[k.name] ?? ''}
                    placeholder={String(k.initial)}
                    onChange={(e) => setDraft((d) => ({ ...d, [k.name]: e.target.value }))}
                    style={{ fontSize: 12, padding: '3px 6px', width: 110 }}
                    aria-label={k.name}
                  />
                </td>
              </tr>
            )),
          ])}
        </tbody>
      </table>
      <div className="row" style={{ gap: 10, padding: 14, alignItems: 'center', flexWrap: 'wrap' }}>
        <button
          type="button"
          className="btn primary"
          disabled={count === 0 || problems.length > 0 || change.isPending}
          onClick={() => change.mutate({ mac: diff })}
        >
          {t('network.mac.save', { count })}
        </button>
        <button
          type="button"
          className="btn ghost"
          disabled={count === 0}
          onClick={() => setDraft(draftOf(keys, net.mac))}
        >
          {t('common.cancel')}
        </button>
        {problems.length > 0 && (
          <span className="mono-tiny" style={{ color: 'var(--err)' }}>
            {problems.join('; ')}
          </span>
        )}
        {change.isError && (
          <span className="mono-tiny" style={{ color: 'var(--err)' }}>
            {t('network.saveFailed')}
          </span>
        )}
        {change.isSuccess && count === 0 && (
          <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
            {t('network.saved', { version: change.data.version, gateways: change.data.gateways })}
          </span>
        )}
      </div>
    </section>
  );
}

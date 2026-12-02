// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  MAC_CONFIG_DEFAULTS,
  MAC_CONFIG_KEYS,
  type MacConfigKey,
  type NetworkConfigView,
} from '@opennrplus/shared';
import { useEffect, useMemo, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useChangeNetwork } from '../../hooks/api/network.js';

type Draft = Partial<Record<MacConfigKey, string>>;

/** The airtime policies' keys have a card of their own (AirtimeCard). */
const KEYS = MAC_CONFIG_KEYS;

function draftOf(mac: Record<string, number>): Draft {
  const d: Draft = {};
  for (const k of KEYS) d[k] = mac[k] == null ? '' : String(mac[k]);
  return d;
}

/**
 * The MAC configuration keys (rule C2, doc/stack/mac.md): each with its
 * default and the value set, empty for the default; grouped by the part
 * of the name before the dot. One save, one new configuration version to
 * every gateway; the radio checks the ranges.
 */
export function MacConfigCard({ net }: { net: NetworkConfigView }) {
  const { t } = useTranslation();
  const change = useChangeNetwork();
  const [draft, setDraft] = useState<Draft>(() => draftOf(net.mac));

  useEffect(() => setDraft(draftOf(net.mac)), [net.mac]);

  const groups = useMemo(() => {
    const m = new Map<string, MacConfigKey[]>();
    for (const k of KEYS) {
      const g = k.split('.')[0] ?? k;
      m.set(g, [...(m.get(g) ?? []), k]);
    }
    return [...m.entries()];
  }, []);

  const diff = useMemo(() => {
    const out: Partial<Record<MacConfigKey, number | null>> = {};
    for (const k of KEYS) {
      const was = net.mac[k] == null ? '' : String(net.mac[k]);
      const now = (draft[k] ?? '').trim();
      if (now !== was) out[k] = now === '' ? null : Number(now);
    }
    return out;
  }, [draft, net.mac]);
  const invalid = Object.values(diff).some((v) => v != null && !Number.isInteger(v));
  const count = Object.keys(diff).length;

  return (
    <section className="card" style={{ marginTop: 16 }}>
      <div className="card-header">
        <span className="card-title">{t('network.mac.title')}</span>
        <div style={{ flex: 1 }} />
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {t('network.mac.hint')}
        </span>
      </div>
      <table className="data-table">
        <thead>
          <tr>
            <th>{t('network.mac.key')}</th>
            <th style={{ width: 120 }}>{t('network.mac.default')}</th>
            <th style={{ width: 160 }}>{t('network.mac.value')}</th>
          </tr>
        </thead>
        <tbody>
          {groups.map(([g, keys]) => [
            <tr key={g} style={{ cursor: 'default' }}>
              <td
                colSpan={3}
                className="mono-tiny"
                style={{ paddingTop: 14, color: 'var(--ink-3)' }}
              >
                {g.toUpperCase()}
              </td>
            </tr>,
            ...keys.map((k) => (
              <tr key={k} style={{ cursor: 'default' }}>
                <td className="mono" style={{ fontSize: 12 }}>
                  {k}
                </td>
                <td className="mono-tiny">{MAC_CONFIG_DEFAULTS[k]}</td>
                <td>
                  <input
                    className="input mono"
                    inputMode="numeric"
                    value={draft[k] ?? ''}
                    placeholder={String(MAC_CONFIG_DEFAULTS[k])}
                    onChange={(e) => setDraft((d) => ({ ...d, [k]: e.target.value }))}
                    style={{ fontSize: 12, padding: '3px 6px', width: 120 }}
                    aria-label={k}
                  />
                </td>
              </tr>
            )),
          ])}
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
        {change.isSuccess && count === 0 && (
          <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
            {t('network.saved', { version: change.data.version, gateways: change.data.gateways })}
          </span>
        )}
      </div>
    </section>
  );
}

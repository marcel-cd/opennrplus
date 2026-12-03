// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  CHANNEL_KEY,
  changeProblems,
  type NetworkConfigChange,
  REPORT_INTERVAL_KEY,
  type SettingKey,
} from '@opennrplus/shared';
import { useState } from 'react';
import { DiagIntervalCard } from '../../components/network/DiagIntervalCard.js';
import { SettingRow } from '../../components/network/SettingRow.js';
import { Card, Empty } from '../../components/ui/Page.js';
import {
  useAirtimePolicies,
  useChangeNetwork,
  useNetwork,
  useNetworkSettings,
} from '../../hooks/api/network.js';
import { ApiError } from '../../lib/api.js';
import { GROUPS, groupOf, keyText } from '../../lib/keys.js';

/** Drafts by key name: a value, or null back to the file's. */
type Drafts = Record<string, number | null>;

/** What the operator may change, and what is fixed in the firmware (plans 4.10, 4.10b, 6.3e). */
export function SettingsTab() {
  const view = useNetworkSettings().data;
  const net = useNetwork().data;
  const policies = useAirtimePolicies().data ?? [];
  const apply = useChangeNetwork();
  const [drafts, setDrafts] = useState<Drafts>({});
  if (!view || !net)
    return (
      <Card>
        <Empty title="Loading…" />
      </Card>
    );
  const label = (p: string) => policies.find((x) => x.name === p)?.label ?? p;
  const report = view.app.find((k) => k.name === REPORT_INTERVAL_KEY);
  const keys: SettingKey[] = [...view.keys, ...(report ? [report] : [])];
  const current = (k: SettingKey) =>
    k.name === CHANNEL_KEY
      ? (net.channel ?? k.initial)
      : k.name === REPORT_INTERVAL_KEY
        ? (net.reportIntervalS ?? k.initial)
        : (net.mac[k.name] ?? k.value);
  const isSet = (k: SettingKey) =>
    k.name === CHANNEL_KEY
      ? net.channel != null
      : k.name === REPORT_INTERVAL_KEY
        ? net.reportIntervalS != null
        : k.name in net.mac;
  const toChange = (): NetworkConfigChange => {
    const c: NetworkConfigChange = {};
    const mac: Record<string, number | null> = {};
    for (const [name, v] of Object.entries(drafts)) {
      if (name === CHANNEL_KEY) c.channel = v;
      else if (name === REPORT_INTERVAL_KEY) c.reportIntervalS = v;
      else mac[name] = v;
    }
    if (Object.keys(mac).length) c.mac = mac;
    return c;
  };
  const n = Object.keys(drafts).length;
  const problems = n ? changeProblems(view, toChange()) : [];
  const err = apply.error instanceof ApiError ? apply.error.message : null;
  const f = view.fixed;
  const draft = (name: string, v: number | null | undefined) =>
    setDrafts((d) => {
      const next = { ...d };
      if (v === undefined) delete next[name];
      else next[name] = v;
      return next;
    });

  return (
    <>
      <Card
        muted
        title="Fixed in the firmware"
        hint={`From firmware/conf/${view.gateways[0]?.confName ?? '…'}.conf. To change these, edit the file and flash every gateway and node again: changed on a running network they would cut the nodes off.`}
      >
        {f && (
          <div style={{ display: 'flex', flexWrap: 'wrap', gap: 10 }}>
            <span className="chip">
              <span className="hint">Speed</span> <b>MCS {f.mcs}</b>{' '}
              <span className="hint mono">ONRP_NET_MCS</span>
            </span>
            <span className="chip">
              <span className="hint">Slot length</span> <b>{f.partLen} subslots</b>{' '}
              <span className="hint mono">ONRP_NET_PART_LEN</span>
            </span>
            <span className="chip">
              <span className="hint">Random access window</span> <b>{f.door} subslots</b>{' '}
              <span className="hint mono">ONRP_NET_DOOR</span>
            </span>
            <span className="chip">
              <span className="hint">Encryption</span> <b>MAC security mode {f.security}</b>
            </span>
            <span className="chip">
              <span className="hint">Largest message</span> <b>{f.sduMax} bytes</b>
            </span>
            <span className="chip">
              <span className="hint">Buffers</span>{' '}
              <b>
                {f.txBufs} out, {f.rxBufs} in
              </b>
            </span>
          </div>
        )}
        {view.mismatch.length > 0 && (
          <span className="error-text">The gateways differ: {view.mismatch.join('; ')}</span>
        )}
      </Card>

      {GROUPS.map((g) => {
        const ks = keys.filter((k) => groupOf(k.name) === g.title);
        if (!ks.length) return null;
        return (
          <Card flush key={g.title} title={g.title}>
            {ks.map((k) => (
              <SettingRow
                key={k.name}
                k={k}
                text={keyText(k.name, label)}
                current={current(k)}
                set={isSet(k)}
                draft={drafts[k.name]}
                onDraft={(v) => draft(k.name, v)}
                onReset={() => draft(k.name, isSet(k) ? null : undefined)}
              />
            ))}
          </Card>
        );
      })}

      <DiagIntervalCard />

      {n > 0 && (
        <section className="pending-bar" aria-label="Changes not applied">
          <div style={{ display: 'flex', flexDirection: 'column', flex: '1 1 360px', minWidth: 0 }}>
            <b>
              {n} change{n === 1 ? '' : 's'} not applied yet
            </b>
            <span style={{ color: '#d4d4d8', fontSize: 13 }}>
              {problems.length
                ? problems.join('; ')
                : (err ??
                  `Goes to every gateway as version ${net.version + 1}; the radio takes it at once, a node when it connects again.`)}
            </span>
          </div>
          <button type="button" className="btn" onClick={() => setDrafts({})}>
            Discard
          </button>
          <button
            type="button"
            className="btn primary"
            disabled={problems.length > 0 || apply.isPending}
            onClick={() => apply.mutate(toChange(), { onSuccess: () => setDrafts({}) })}
          >
            Apply
          </button>
        </section>
      )}
    </>
  );
}

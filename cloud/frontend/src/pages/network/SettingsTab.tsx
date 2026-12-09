// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  CHANNEL_REF,
  changeProblems,
  macField,
  type NetworkConfigChange,
  REPORT_INTERVAL_REF,
  type Setting,
  type SettingRef,
  sameRef,
  settingsOf,
} from '@opennrplus/shared';
import { useState } from 'react';
import { DiagIntervalCard } from '../../components/network/DiagIntervalCard.js';
import { SettingRow } from '../../components/network/SettingRow.js';
import { Card, Empty } from '../../components/ui/Page.js';
import {
  useAirtimeProfiles,
  useChangeNetwork,
  useNetwork,
  useNetworkSettings,
} from '../../hooks/api/network.js';
import { ApiError } from '../../lib/api.js';
import { GROUPS, groupOf, keyText } from '../../lib/keys.js';

/** A setting not applied yet: a value, or null back to the file's. */
interface Draft {
  ref: SettingRef;
  value: number | null;
}
/** The drafts by setting (React's keys only). */
type Drafts = Record<string, Draft>;
const keyOf = (r: SettingRef) => JSON.stringify(r);

/** What the operator may change, and what is fixed in the firmware (plans 4.10, 4.10b, 6.3e). */
export function SettingsTab() {
  const view = useNetworkSettings().data;
  const net = useNetwork().data;
  const profiles = useAirtimeProfiles().data ?? [];
  const apply = useChangeNetwork();
  const [drafts, setDrafts] = useState<Drafts>({});
  if (!view || !net)
    return (
      <Card>
        <Empty title="Loading…" />
      </Card>
    );
  const label = (id: number) => profiles.find((x) => x.id === id)?.label ?? `Profile ${id}`;
  // The diagnostics interval has a card of its own.
  const rows = settingsOf(view).filter(
    (s) => s.ref.kind !== 'app' || sameRef(s.ref, REPORT_INTERVAL_REF),
  );
  /** What the operator stored for a setting, if anything. */
  const stored = (r: SettingRef): number | undefined => {
    if (sameRef(r, CHANNEL_REF)) return net.channel ?? undefined;
    if (sameRef(r, REPORT_INTERVAL_REF)) return net.reportIntervalS ?? undefined;
    if (r.kind === 'mac') return macField(net.mac, r.group, r.field);
    if (r.kind === 'airtime') {
      const a = net.mac.airtime?.find((x) => x.profile === r.profile && x.field === r.field);
      return a?.value ?? undefined;
    }
    return undefined;
  };
  const own = (s: Setting) => sameRef(s.ref, CHANNEL_REF) || sameRef(s.ref, REPORT_INTERVAL_REF);
  const current = (s: Setting) => stored(s.ref) ?? (own(s) ? s.initial : s.value);
  const isSet = (s: Setting) => stored(s.ref) !== undefined;
  const toChange = (): NetworkConfigChange => {
    const c: NetworkConfigChange = {};
    const mac: Record<string, Record<string, number | null>> = {};
    const airtime: NonNullable<NetworkConfigChange['airtime']> = [];
    for (const { ref, value } of Object.values(drafts)) {
      if (sameRef(ref, CHANNEL_REF)) c.channel = value;
      else if (sameRef(ref, REPORT_INTERVAL_REF)) c.reportIntervalS = value;
      else if (ref.kind === 'mac') mac[ref.group] = { ...mac[ref.group], [ref.field]: value };
      else if (ref.kind === 'airtime')
        airtime.push({ profile: ref.profile, field: ref.field, value });
    }
    if (Object.keys(mac).length) c.mac = mac;
    if (airtime.length) c.airtime = airtime;
    return c;
  };
  const n = Object.keys(drafts).length;
  const problems = n ? changeProblems(view, toChange()) : [];
  const err = apply.error instanceof ApiError ? apply.error.message : null;
  const f = view.fixed;
  const draft = (ref: SettingRef, v: number | null | undefined) =>
    setDrafts((d) => {
      const next = { ...d };
      if (v === undefined) delete next[keyOf(ref)];
      else next[keyOf(ref)] = { ref, value: v };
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
        const ks = rows.filter((s) => groupOf(s.ref) === g.title);
        if (!ks.length) return null;
        return (
          <Card flush key={g.title} title={g.title}>
            {ks.map((s) => (
              <SettingRow
                key={keyOf(s.ref)}
                k={s}
                text={keyText(s.ref, label)}
                current={current(s)}
                set={isSet(s)}
                draft={drafts[keyOf(s.ref)]?.value}
                onDraft={(v) => draft(s.ref, v)}
                onReset={() => draft(s.ref, isSet(s) ? null : undefined)}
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

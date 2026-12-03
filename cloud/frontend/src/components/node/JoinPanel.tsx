// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useState } from 'react';
import { useGateways } from '../../hooks/api/gateways.js';
import { useCloseJoining, useOpenJoining } from '../../hooks/api/joining.js';
import {
  useApproveClaim,
  usePendingClaims,
  useRejectClaim,
} from '../../hooks/api/pending-claims.js';
import { fmtDateTime, groupHex } from '../../lib/format.js';
import { useConfirm } from '../ConfirmProvider.js';
import { Card, Hint } from '../ui/Page.js';

const FOR = [
  { s: 120, l: '2 min' },
  { s: 300, l: '5 min' },
  { s: 600, l: '10 min' },
  { s: 3600, l: '1 hour' },
];

/** Joining opened here, and the nodes waiting for a decision (J2 Remote). */
export function JoinPanel() {
  const gateways = (useGateways().data ?? []).filter((g) => g.enrolledAt);
  const [where, setWhere] = useState<string>('');
  const [secs, setSecs] = useState(120);
  const open = useOpenJoining(where || null);
  const close = useCloseJoining(where || null);
  const pending = usePendingClaims().data ?? [];
  const approve = useApproveClaim();
  const block = useRejectClaim();
  const confirm = useConfirm();
  const openAt = gateways.filter((g) => (g.joiningLeftSec ?? 0) !== 0);

  const doBlock = async (eui64Hex: string) => {
    const ok = await confirm({
      title: 'Block this node?',
      message:
        'Every gateway refuses it from now on. A joined node is removed and the network keys change.',
      confirmLabel: 'Block',
      danger: true,
    });
    if (ok) block.mutate({ eui64Hex, reason: 'blocked by the operator' });
  };

  return (
    <Card title="Approve it here" hint="Open joining, then decide for each node that asks.">
      <div className="form-row">
        <label className="lbl">
          <span>Where</span>
          <select className="field" value={where} onChange={(e) => setWhere(e.target.value)}>
            <option value="">All gateways</option>
            {gateways.map((g) => (
              <option key={g.id} value={g.id}>
                {g.name ?? g.code}
              </option>
            ))}
          </select>
        </label>
        <label className="lbl">
          <span>For</span>
          <select className="field" value={secs} onChange={(e) => setSecs(Number(e.target.value))}>
            {FOR.map((f) => (
              <option key={f.s} value={f.s}>
                {f.l}
              </option>
            ))}
          </select>
        </label>
        <button
          type="button"
          className="btn primary"
          disabled={open.isPending}
          onClick={() => open.mutate({ seconds: secs })}
        >
          Open joining
        </button>
        <button
          type="button"
          className="btn"
          disabled={close.isPending}
          onClick={() => close.mutate()}
        >
          Close
        </button>
        <Hint>
          {openAt.length
            ? `Open at ${openAt.map((g) => `${g.name ?? g.code} (${g.joiningLeftSec === -1 ? 'until closed' : `${Math.ceil((g.joiningLeftSec ?? 0) / 60)} min left`})`).join(', ')}`
            : 'Closed at every gateway.'}
        </Hint>
      </div>
      <ol style={{ margin: 0, paddingLeft: 20, display: 'flex', flexDirection: 'column', gap: 6 }}>
        <li>
          Switch the node on, or hold its button for 3 seconds. Its LED blinks blue while it
          searches every channel for a gateway whose beacons say joining is open.
        </li>
        <li>
          It joins on a plain link for the join only and proves itself with its own key (EDHOC). It
          appears below: compare its key fingerprint with the one the node shows (
          <span className="mono">id</span> on its shell).
        </li>
        <li>
          Approve it. The gateway hands it the network keys and its Long RD ID (CoJP); it connects
          again encrypted and its first reading follows within a minute.
        </li>
      </ol>
      {pending.map((p) => (
        <div
          key={p.eui64}
          className="card"
          style={{
            padding: '14px 16px',
            display: 'flex',
            flexWrap: 'wrap',
            gap: 16,
            alignItems: 'center',
            borderColor: p.claimState === 'blocked' ? 'var(--border)' : 'var(--accent)',
          }}
        >
          <div
            style={{
              display: 'flex',
              flexDirection: 'column',
              gap: 2,
              flex: '1 1 300px',
              minWidth: 0,
            }}
          >
            <span style={{ fontWeight: 600 }}>
              {p.claimState === 'blocked' ? 'Blocked' : 'Waiting for approval'}:{' '}
              <span className="mono">{p.eui64}</span>
            </span>
            <Hint>
              Key fingerprint{' '}
              <span className="mono">
                {p.keyFingerprint ? groupHex(p.keyFingerprint) : 'not known'}
              </span>{' '}
              · since {fmtDateTime(p.changedAt)}
              {p.blockedReason ? ` · ${p.blockedReason}` : ''}
            </Hint>
          </div>
          {p.claimState === 'pending_admin' && (
            <div style={{ display: 'flex', gap: 8 }}>
              <button type="button" className="btn danger" onClick={() => void doBlock(p.eui64)}>
                Block
              </button>
              <button
                type="button"
                className="btn primary"
                disabled={approve.isPending}
                onClick={() => approve.mutate(p.eui64)}
              >
                Approve
              </button>
            </div>
          )}
        </div>
      ))}
      {pending.length === 0 && <Hint>No node is waiting.</Hint>}
    </Card>
  );
}

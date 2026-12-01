// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { PendingClaim } from '@opennrplus/shared';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { JoiningControl } from '../components/JoiningControl.js';
import { useApproveClaim, usePendingClaims, useRejectClaim } from '../hooks/api/pending-claims.js';
import { groupHex } from '../lib/hex.js';
import { formatAgo } from '../lib/time-zone.js';

function stateTone(s: PendingClaim['claimState']): 'warn' | 'err' {
  return s === 'blocked' ? 'err' : 'warn';
}

/**
 * Joins waiting for the operator (Approve / Reject) and refused ones.
 * Approve / Reject only set a flag in the node registry; the node re-sends
 * its Join_Request every ~30 s and gets the Join Response (or the refusal)
 * on that poll (RFC 9031 CoJP).
 */
export function PendingClaimsPage() {
  const { t } = useTranslation();
  const claims = usePendingClaims();
  const approve = useApproveClaim();
  const reject = useRejectClaim();
  const [rejectingEui, setRejectingEui] = useState<string | null>(null);
  const [rejectReason, setRejectReason] = useState('');

  const onApprove = (c: PendingClaim) => {
    if (approve.isPending) return;
    approve.mutate(c.eui64);
  };
  const onReject = (c: PendingClaim) => {
    if (!rejectReason.trim()) return;
    reject.mutate(
      { eui64Hex: c.eui64, reason: rejectReason.trim() },
      {
        onSuccess: () => {
          setRejectingEui(null);
          setRejectReason('');
        },
      },
    );
  };

  const rows = claims.data ?? [];

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16, padding: 20 }}>
      <header style={{ display: 'flex', alignItems: 'baseline', gap: 12 }}>
        <h1 style={{ margin: 0, fontSize: 22, fontWeight: 600 }}>{t('pendingClaims.title')}</h1>
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {t('pendingClaims.subtitle')}
        </span>
      </header>
      <JoiningControl gateway={null} />

      <section className="card" style={{ padding: 0, overflow: 'hidden' }}>
        {claims.isLoading && <div className="loading">{t('common.loading')}</div>}
        {!claims.isLoading && rows.length === 0 && (
          <div
            className="mono-tiny"
            style={{ padding: 24, color: 'var(--ink-3)', textAlign: 'center' }}
          >
            {t('pendingClaims.empty')}
          </div>
        )}
        {rows.length > 0 && (
          <table className="data-table" style={{ width: '100%' }}>
            <thead>
              <tr>
                <th>{t('pendingClaims.col.serial')}</th>
                <th>{t('pendingClaims.col.eui64')}</th>
                <th>{t('pendingClaims.col.key')}</th>
                <th>{t('pendingClaims.col.state')}</th>
                <th>{t('pendingClaims.col.since')}</th>
                <th />
              </tr>
            </thead>
            <tbody>
              {rows.map((c) => (
                <tr key={c.eui64}>
                  <td className="mono" style={{ padding: '10px 14px', fontSize: 12 }}>
                    {c.serial ?? '—'}
                  </td>
                  <td className="mono-tiny" style={{ padding: '10px 14px', color: 'var(--ink-2)' }}>
                    {c.eui64}
                  </td>
                  <td className="mono-tiny" style={{ padding: '10px 14px' }}>
                    {c.keyFingerprint ? groupHex(c.keyFingerprint) : '—'}
                  </td>
                  <td style={{ padding: '10px 14px' }}>
                    <span
                      className="row"
                      style={{
                        gap: 6,
                        alignItems: 'center',
                        fontSize: 11,
                        textTransform: 'uppercase',
                      }}
                    >
                      <span className={`dot ${stateTone(c.claimState)}`} />
                      {t(`pendingClaims.state.${c.claimState}`)}
                    </span>
                    {c.blockedReason && (
                      <div
                        className="mono-tiny"
                        style={{ color: 'var(--err)', marginTop: 2, fontSize: 10 }}
                      >
                        {c.blockedReason}
                      </div>
                    )}
                  </td>
                  <td className="mono-tiny" style={{ padding: '10px 14px' }}>
                    {formatAgo(c.changedAt)}
                  </td>
                  <td style={{ padding: '10px 14px', textAlign: 'right' }}>
                    {c.claimState === 'pending_admin' && rejectingEui !== c.eui64 && (
                      <div style={{ display: 'inline-flex', gap: 8 }}>
                        <button
                          type="button"
                          className="btn primary sm"
                          onClick={() => onApprove(c)}
                          disabled={approve.isPending}
                        >
                          {c.adminApproved
                            ? t('pendingClaims.actions.approvedAwaitingPoll')
                            : t('pendingClaims.actions.approve')}
                        </button>
                        <button
                          type="button"
                          className="btn ghost sm"
                          onClick={() => {
                            setRejectingEui(c.eui64);
                            setRejectReason('');
                          }}
                        >
                          {t('pendingClaims.actions.reject')}
                        </button>
                      </div>
                    )}
                    {rejectingEui === c.eui64 && (
                      <div
                        style={{
                          display: 'inline-flex',
                          gap: 6,
                          alignItems: 'center',
                        }}
                      >
                        <input
                          type="text"
                          autoFocus
                          value={rejectReason}
                          onChange={(e) => setRejectReason(e.target.value)}
                          placeholder={t('pendingClaims.actions.reasonPlaceholder')}
                          style={{
                            fontSize: 12,
                            padding: '4px 8px',
                            border: '1px solid var(--line)',
                            borderRadius: 4,
                            minWidth: 200,
                          }}
                        />
                        <button
                          type="button"
                          className="btn primary sm"
                          onClick={() => onReject(c)}
                          disabled={!rejectReason.trim() || reject.isPending}
                        >
                          {t('pendingClaims.actions.confirmReject')}
                        </button>
                        <button
                          type="button"
                          className="btn ghost sm"
                          onClick={() => {
                            setRejectingEui(null);
                            setRejectReason('');
                          }}
                        >
                          {t('pendingClaims.actions.cancel')}
                        </button>
                      </div>
                    )}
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

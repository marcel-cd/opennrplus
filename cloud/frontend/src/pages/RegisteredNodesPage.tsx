// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { hwModelLabel, type NodeRegistryEntry } from '@opennrplus/shared';
import { useTranslation } from 'react-i18next';
import { useRegisteredNodes } from '../hooks/api/registered-nodes.js';
import { formatAgo } from '../lib/time-zone.js';

type ShownState = NodeRegistryEntry['claimState'] | 'known' | 'released' | 'approved';

/** The state as the gateways see it (plan 3.4d1): a node registered by the
 * lab tool and not joined since is Known, one joined before and released
 * is not; an approved one waits for its next Join Request. */
function shownState(n: NodeRegistryEntry): ShownState {
  if (n.claimState === 'unclaimed' && n.publicKeyHex) {
    return n.admittedAt == null ? 'known' : 'released';
  }
  if (n.claimState === 'pending_admin' && n.adminApproved) return 'approved';
  return n.claimState;
}

function stateTone(s: ShownState): 'ok' | 'warn' | 'err' | 'idle' {
  if (s === 'committed') return 'ok';
  if (s === 'pending_admin' || s === 'approved') return 'warn';
  if (s === 'blocked') return 'err';
  return 'idle';
}

const cell = { padding: '10px 14px' } as const;

/** "3263d2d66636fe5e…" as "3263 d2d6 6636 fe5e …": easier to compare by eye. */
function groupHex(h: string): string {
  return h.match(/.{1,4}/g)?.join(' ') ?? h;
}

/**
 * Every node the cloud knows (doc/cloud/cojp.md): the ones the lab tool
 * registered (doc/node/identity.md) and the ones a gateway admitted
 * (plan 3.4b), with how and where they joined. Read only.
 */
export function RegisteredNodesPage() {
  const { t } = useTranslation();
  const nodes = useRegisteredNodes();
  const rows = nodes.data ?? [];

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16, padding: 20 }}>
      <header style={{ display: 'flex', alignItems: 'baseline', gap: 12 }}>
        <h1 style={{ margin: 0, fontSize: 22, fontWeight: 600 }}>{t('registeredNodes.title')}</h1>
        <span className="mono-tiny" style={{ color: 'var(--ink-3)' }}>
          {t('registeredNodes.subtitle')}
        </span>
      </header>

      <section className="card" style={{ padding: 0, overflow: 'hidden' }}>
        {nodes.isLoading && <div className="loading">{t('common.loading')}</div>}
        {!nodes.isLoading && rows.length === 0 && (
          <div
            className="mono-tiny"
            style={{ padding: 24, color: 'var(--ink-3)', textAlign: 'center' }}
          >
            {t('registeredNodes.empty')}
          </div>
        )}
        {rows.length > 0 && (
          <table className="data-table" style={{ width: '100%' }}>
            <thead>
              <tr>
                <th>{t('registeredNodes.col.serial')}</th>
                <th>{t('registeredNodes.col.eui64')}</th>
                <th>{t('registeredNodes.col.hwModel')}</th>
                <th>{t('registeredNodes.col.key')}</th>
                <th>{t('registeredNodes.col.state')}</th>
                <th>{t('registeredNodes.col.longRdId')}</th>
                <th>{t('registeredNodes.col.how')}</th>
                <th>{t('registeredNodes.col.registered')}</th>
              </tr>
            </thead>
            <tbody>
              {rows.map((n) => (
                <tr key={n.eui64}>
                  <td className="mono" style={{ ...cell, fontSize: 12 }}>
                    {n.serial ?? '—'}
                  </td>
                  <td className="mono-tiny" style={{ ...cell, color: 'var(--ink-2)' }}>
                    {n.eui64}
                  </td>
                  <td style={{ ...cell, fontSize: 12 }}>{hwModelLabel(n.hwModel)}</td>
                  <td className="mono-tiny" style={{ ...cell, color: 'var(--ink-2)' }}>
                    {n.keyFingerprint ? groupHex(n.keyFingerprint) : '—'}
                  </td>
                  <td style={cell}>
                    <span
                      className="row"
                      style={{
                        gap: 6,
                        alignItems: 'center',
                        fontSize: 11,
                        textTransform: 'uppercase',
                      }}
                    >
                      <span className={`dot ${stateTone(shownState(n))}`} />
                      {t(`registeredNodes.state.${shownState(n)}`)}
                    </span>
                  </td>
                  <td className="mono-tiny" style={cell}>
                    {n.longRdId == null ? '—' : `0x${n.longRdId.toString(16).padStart(4, '0')}`}
                  </td>
                  <td className="mono-tiny" style={cell}>
                    {n.admittedHow
                      ? `${t(`joinLog.how.${n.admittedHow}`)} · ${n.admittedBy ?? '—'}`
                      : '—'}
                  </td>
                  <td className="mono-tiny" style={cell}>
                    {formatAgo(n.createdAt)}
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

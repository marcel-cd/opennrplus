// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useCloseJoining, useOpenJoining } from '../hooks/api/joining.js';
import { useFormatDate } from '../lib/time-zone.js';

const DURATIONS = [
  { key: '10m', seconds: 600 },
  { key: '1h', seconds: 3600 },
  { key: '8h', seconds: 28_800 },
  { key: 'untilClosed', seconds: null },
] as const;
type DurationKey = (typeof DURATIONS)[number]['key'];

interface JoiningState {
  open: boolean;
  how: Gateway['joiningHow'];
  /** null: until closed. */
  until: Date | null;
}

/** Joining at a gateway, from its last status (sent at once on a change). */
export function joiningState(g: Gateway): JoiningState {
  const left = g.joiningLeftSec ?? 0;
  if (left === 0 || !g.lastSeenAt) return { open: false, how: null, until: null };
  if (left === -1) return { open: true, how: g.joiningHow, until: null };
  const until = new Date(new Date(g.lastSeenAt).getTime() + left * 1000);
  return until > new Date()
    ? { open: true, how: g.joiningHow, until }
    : { open: false, how: null, until: null };
}

const box = {
  display: 'flex',
  alignItems: 'center',
  gap: 10,
  flexWrap: 'wrap',
  padding: '8px 12px',
  border: '1px solid var(--line)',
  borderRadius: 'var(--radius)',
  background: 'var(--paper)',
} as const;

/**
 * Joining opened by the operator (plan 3.4d2, doc/architecture.md J2
 * Remote), at one gateway or at every gateway (`gateway` null). Closed: a
 * duration and "Open joining". Open for the operator: until when, and
 * "Close joining". While it is open an unknown node waits under "Pending
 * joins" until approved; Known nodes get in by themselves. A window opened
 * at the gateway itself (Local, its button) is shown, not closed from here.
 */
export function JoiningControl({ gateway }: { gateway: Gateway | null }) {
  const { t } = useTranslation();
  const formatDate = useFormatDate();
  const [duration, setDuration] = useState<DurationKey>('10m');
  const open = useOpenJoining(gateway?.id ?? null);
  const close = useCloseJoining(gateway?.id ?? null);
  const state = gateway ? joiningState(gateway) : null;
  const busy = open.isPending || close.isPending;
  const remoteOpen = state?.open === true && state.how === 'remote';
  const until = state?.until
    ? t('joining.until', { time: formatDate(state.until, { hour: '2-digit', minute: '2-digit' }) })
    : t('joining.untilClosed');

  const onOpen = () => {
    const d = DURATIONS.find((x) => x.key === duration) ?? DURATIONS[0];
    open.mutate({ seconds: d.seconds });
  };

  return (
    <div style={box}>
      <span className="label" style={{ margin: 0 }}>
        {t('joining.title')}
      </span>
      {state && (
        <span className="row" style={{ alignItems: 'center', gap: 6, fontSize: 12 }}>
          <span className={`dot ${state.open ? 'warn' : 'idle'}`} />
          {!state.open && t('joining.closed')}
          {state.open && (
            <>
              <strong style={{ fontWeight: 600 }}>
                {t(state.how === 'remote' ? 'joining.openRemote' : 'joining.openLocal')}
              </strong>
              <span style={{ color: 'var(--ink-3)' }}>{until}</span>
            </>
          )}
        </span>
      )}
      <span style={{ flex: 1 }} />
      {!remoteOpen && (
        <>
          <select
            className="select"
            style={{ width: 'auto' }}
            value={duration}
            disabled={busy}
            onChange={(e) => setDuration(e.target.value as DurationKey)}
            aria-label={t('joining.durationLabel')}
          >
            {DURATIONS.map((d) => (
              <option key={d.key} value={d.key}>
                {t(`joining.duration.${d.key}`)}
              </option>
            ))}
          </select>
          <button type="button" className="btn primary" disabled={busy} onClick={onOpen}>
            {gateway ? t('joining.open') : t('joining.openEverywhere')}
          </button>
        </>
      )}
      {(remoteOpen || !gateway) && (
        <button type="button" className="btn" disabled={busy} onClick={() => close.mutate()}>
          {gateway ? t('joining.close') : t('joining.closeEverywhere')}
        </button>
      )}
      {(open.isError || close.isError) && (
        <span className="mono-tiny" style={{ color: 'var(--err)' }}>
          {t('joining.failed')}
        </span>
      )}
    </div>
  );
}

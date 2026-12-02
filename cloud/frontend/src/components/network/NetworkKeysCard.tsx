// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NetworkConfigView } from '@opennrplus/shared';
import { useTranslation } from 'react-i18next';
import { useRekey } from '../../hooks/api/network.js';
import { useFormatDate } from '../../lib/time-zone.js';
import { useConfirm } from '../ConfirmProvider.js';

/**
 * The network's MAC keys (plan 5.5, K2): their Key Index, a running rekey
 * and its phase, and "Change network keys". A release or block of a
 * joined node starts one by itself.
 */
export function NetworkKeysCard({ net }: { net: NetworkConfigView }) {
  const { t } = useTranslation();
  const formatDate = useFormatDate();
  const confirm = useConfirm();
  const rekey = useRekey();

  const onRekey = async () => {
    const ok = await confirm({
      title: t('network.keys.rekeyTitle'),
      message: t('network.keys.rekeyConfirm'),
      confirmLabel: t('network.keys.rekey'),
    });
    if (ok) rekey.mutate();
  };

  return (
    <section className="card" style={{ padding: 20, marginTop: 16 }}>
      <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
        <span className="card-title">{t('network.keys.title')}</span>
      </div>
      <div className="row" style={{ gap: 24, alignItems: 'flex-start', flexWrap: 'wrap' }}>
        <div className="stat" style={{ padding: 12, minWidth: 140 }}>
          <div className="label">{t('network.keys.index')}</div>
          <div className="value" style={{ fontSize: 22 }}>
            {net.keyIndex}
          </div>
        </div>
        <div style={{ flex: 1, minWidth: 260 }}>
          {net.rekey ? (
            <>
              <span className="chip warn">{t(`network.keys.phase.${net.rekey.phase}`)}</span>
              <div style={{ fontSize: 13, marginTop: 8 }}>
                {t(`network.keys.phaseHint.${net.rekey.phase}`, {
                  until: formatDate(net.rekey.endsAt, { timeStyle: 'short' }),
                })}
              </div>
              <div className="mono-tiny" style={{ marginTop: 6, color: 'var(--ink-3)' }}>
                {t('network.keys.reason', { reason: net.rekey.reason })}
              </div>
            </>
          ) : (
            <div style={{ fontSize: 13, color: 'var(--ink-2)' }}>{t('network.keys.idle')}</div>
          )}
          <div style={{ marginTop: 12 }}>
            <button
              type="button"
              className="btn"
              disabled={rekey.isPending}
              onClick={() => void onRekey()}
            >
              {t('network.keys.rekey')}
            </button>
          </div>
        </div>
      </div>
    </section>
  );
}

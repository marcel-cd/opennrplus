// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useNavigate } from '@tanstack/react-router';
import { useEffect } from 'react';
import { useTranslation } from 'react-i18next';
import { useGateways } from '../hooks/api/gateways.js';

export function GatewaysEmpty() {
  const { t } = useTranslation();
  const navigate = useNavigate();
  const gateways = useGateways();
  const hasAny = gateways.data && gateways.data.length > 0;

  // Open the first gateway, so /gateways never shows a blank pane when one exists.
  useEffect(() => {
    const first = gateways.data?.[0];
    if (first) {
      void navigate({
        to: '/gateways/$gatewayId',
        params: { gatewayId: first.id },
        replace: true,
      });
    }
  }, [gateways.data, navigate]);

  return (
    <div
      style={{
        height: '100%',
        display: 'grid',
        placeItems: 'center',
        color: 'var(--ink-3)',
        padding: 40,
      }}
    >
      <div style={{ textAlign: 'center', maxWidth: 360 }}>
        <div className="mono-tiny" style={{ marginBottom: 8 }}>
          {t('gateways.title').toUpperCase()}
        </div>
        <h2 style={{ fontSize: 16, fontWeight: 600, color: 'var(--ink-0)', marginTop: 0 }}>
          {hasAny ? t('gateways.pickOne') : t('gateways.empty')}
        </h2>
        <p style={{ fontSize: 12, lineHeight: 1.55, marginTop: 8 }}>{t('gateways.pickHint')}</p>
      </div>
    </div>
  );
}

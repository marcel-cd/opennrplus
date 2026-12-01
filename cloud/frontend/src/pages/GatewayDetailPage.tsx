// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useNavigate, useSearch } from '@tanstack/react-router';
import { useTranslation } from 'react-i18next';
import { JoiningControl } from '../components/JoiningControl.js';
import { useGateways } from '../hooks/api/gateways.js';
import { GatewayOverviewTab } from './gateways/GatewayOverviewTab.js';
import { GatewaySecurityTab } from './gateways/GatewaySecurityTab.js';
import { GatewaySettingsTab } from './gateways/GatewaySettingsTab.js';

type TabKey = 'overview' | 'security' | 'settings';

interface Props {
  gatewayId: string;
}

export function GatewayDetailPage({ gatewayId }: Props) {
  const { t } = useTranslation();
  // Read from the list query the side rail uses, so the two never disagree.
  const gateways = useGateways();
  const g = gateways.data?.find((row) => row.id === gatewayId);
  const search = useSearch({ from: '/_admin/gateways/$gatewayId' });
  const navigate = useNavigate();
  const tab: TabKey = search.tab ?? 'overview';

  const setTab = (next: TabKey) =>
    navigate({
      to: '/gateways/$gatewayId',
      params: { gatewayId },
      search: next === 'overview' ? {} : { tab: next },
      replace: true,
    });

  if (!g) {
    return <div className="page loading">{t('common.loading')}</div>;
  }

  const tabs: Array<{ id: TabKey; label: string }> = [
    { id: 'overview', label: t('gateways.tabs.overview') },
    { id: 'security', label: t('gateways.tabs.security') },
    { id: 'settings', label: t('gateways.tabs.settings') },
  ];

  return (
    <div className="project-detail">
      <header className="project-detail-head">
        <div className="row between" style={{ alignItems: 'flex-start', gap: 16 }}>
          <div style={{ flex: 1, minWidth: 0 }}>
            <div className="row" style={{ alignItems: 'center', gap: 10, flexWrap: 'wrap' }}>
              <span
                style={{
                  width: 14,
                  height: 14,
                  borderRadius: 3,
                  background: g.color,
                  flexShrink: 0,
                }}
              />
              <h1 style={{ margin: 0, fontSize: 22, fontWeight: 600 }}>{g.name ?? g.code}</h1>
              <span className="chip mono">{g.code}</span>
              {g.firmware && <span className="chip">v{g.firmware}</span>}
              {g.region && <span className="chip">{g.region}</span>}
            </div>
            <div style={{ marginTop: 10, maxWidth: 760 }}>
              <JoiningControl gateway={g} />
            </div>
            {g.description && (
              <p
                className="mono-tiny"
                style={{
                  color: 'var(--ink-3)',
                  lineHeight: 1.5,
                  margin: '6px 0 0 0',
                  maxWidth: 720,
                }}
              >
                {g.description}
              </p>
            )}
          </div>
        </div>

        <nav className="project-tabs">
          {tabs.map((tb) => (
            <button
              key={tb.id}
              type="button"
              className={`project-tab${tab === tb.id ? ' active' : ''}`}
              onClick={() => setTab(tb.id)}
            >
              {tb.label}
            </button>
          ))}
        </nav>
      </header>

      <div className="project-tab-body">
        {tab === 'overview' && <GatewayOverviewTab gateway={g} />}
        {tab === 'security' && <GatewaySecurityTab gateway={g} />}
        {tab === 'settings' && (
          <GatewaySettingsTab gateway={g} onDeleted={() => navigate({ to: '/gateways' })} />
        )}
      </div>
    </div>
  );
}

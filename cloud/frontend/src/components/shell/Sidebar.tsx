// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { GATEWAY_ONLINE_THRESHOLD_MS, type Gateway } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import type { ComponentType, SVGProps } from 'react';
import { useTranslation } from 'react-i18next';
import { useDevices } from '../../hooks/api/devices.js';
import { useGateways } from '../../hooks/api/gateways.js';
import { usePendingClaims } from '../../hooks/api/pending-claims.js';
import { useRegisteredNodes } from '../../hooks/api/registered-nodes.js';
import { useSidebarStore } from '../../stores/ui.js';
import { IconChip, IconDevices, IconLog, IconMesh, IconSettings } from './Icons.js';

type IconType = ComponentType<SVGProps<SVGSVGElement> & { size?: number }>;
type BadgeKey = 'gateways' | 'registered' | 'pending' | 'devices';

interface NavItem {
  id: string;
  to: string;
  labelKey: string;
  icon: IconType;
  badgeKey?: BadgeKey;
}

const NAV: NavItem[] = [
  {
    id: 'gateways',
    to: '/gateways',
    labelKey: 'nav.gateways',
    icon: IconMesh,
    badgeKey: 'gateways',
  },
  {
    id: 'registered-nodes',
    to: '/registered-nodes',
    labelKey: 'nav.registeredNodes',
    icon: IconChip,
    badgeKey: 'registered',
  },
  {
    id: 'pending-claims',
    to: '/pending-claims',
    labelKey: 'nav.pendingClaims',
    icon: IconLog,
    badgeKey: 'pending',
  },
  {
    id: 'devices',
    to: '/devices',
    labelKey: 'nav.devices',
    icon: IconDevices,
    badgeKey: 'devices',
  },
  {
    id: 'join-log',
    to: '/join-log',
    labelKey: 'nav.joinLog',
    icon: IconLog,
  },
  {
    id: 'network',
    to: '/network',
    labelKey: 'nav.network',
    icon: IconSettings,
  },
];

export function Sidebar() {
  const { t } = useTranslation();
  const collapsed = useSidebarStore((s) => s.collapsed);
  const toggle = useSidebarStore((s) => s.toggle);

  const gateways = useGateways();
  const devices = useDevices();
  const pending = usePendingClaims();
  const registered = useRegisteredNodes();
  const badges: Record<BadgeKey, number | undefined> = {
    gateways: gateways.data?.length,
    registered: registered.data?.length,
    // Only joins the operator can act on; blocked ones are history.
    pending: pending.data?.filter((c) => c.claimState === 'pending_admin').length,
    devices: devices.data?.length,
  };

  // Derived from the realtime gateway list, so it flips with the heartbeats.
  const footer = summariseGateways(gateways.data ?? [], t);

  return (
    <aside className={`sidebar ${collapsed ? 'collapsed' : ''}`}>
      <div className="sidebar-brand">
        <div className="mark" />
        {!collapsed && (
          <div>
            <div className="name">OpenNR+</div>
            <div className="role">{t('shell.operator')}</div>
          </div>
        )}
        <button
          type="button"
          className="sidebar-toggle"
          onClick={toggle}
          title={collapsed ? t('shell.sidebar.expand') : t('shell.sidebar.collapse')}
          aria-label={t('shell.sidebar.toggle')}
        >
          <svg
            width="12"
            height="12"
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="2"
            strokeLinecap="round"
            strokeLinejoin="round"
            aria-hidden="true"
          >
            {collapsed ? <path d="M9 18l6-6-6-6" /> : <path d="M15 18l-6-6 6-6" />}
          </svg>
        </button>
      </div>

      {NAV.map((item) => {
        const IconComp = item.icon;
        const badge = item.badgeKey ? badges[item.badgeKey] : undefined;
        const label = t(item.labelKey);
        return (
          <Link
            key={item.id}
            to={item.to}
            // The function form replaces the search; the object form would
            // carry the previous page's params over.
            search={() => ({}) as Record<string, never>}
            className="nav-item"
            activeProps={{ className: 'active' }}
            title={collapsed ? label : undefined}
          >
            <span className="icon">
              <IconComp />
            </span>
            {!collapsed && <span>{label}</span>}
            {!collapsed && badge != null && badge > 0 && <span className="badge">{badge}</span>}
          </Link>
        );
      })}

      {!collapsed && (
        <div className="sidebar-footer">
          <div title={footer.tooltip}>
            <span className="status-dot" style={{ background: toneColor(footer.tone) }} />
            {footer.line1}
          </div>
          {footer.line2 && <div style={{ color: 'var(--ink-3)' }}>{footer.line2}</div>}
          {footer.line3 && (
            <div style={{ color: 'var(--ink-4)', marginTop: 2 }}>{footer.line3}</div>
          )}
          <div style={{ color: 'var(--ink-4)', marginTop: 2 }}>
            {t('shell.footer.cloud', { version: __APP_VERSION__ })}
          </div>
        </div>
      )}
      {collapsed && (
        <div className="sidebar-footer collapsed-footer" title={footer.tooltip}>
          <span className="status-dot" style={{ background: toneColor(footer.tone) }} />
        </div>
      )}
    </aside>
  );
}

function toneColor(tone: FooterSummary['tone']): string {
  if (tone === 'ok') return 'var(--ok)';
  if (tone === 'warn') return 'var(--warn)';
  if (tone === 'err') return 'var(--err)';
  return 'var(--ink-4)';
}

interface FooterSummary {
  line1: string;
  line2: string | null;
  line3: string | null;
  /** `ok` all gateways online, `warn` mixed, `err` none, `idle` none claimed. */
  tone: 'ok' | 'warn' | 'err' | 'idle';
  /** Tooltip used when collapsed — matches the longest readable form. */
  tooltip: string;
}

type Translate = ReturnType<typeof useTranslation>['t'];

function summariseGateways(list: Gateway[], t: Translate): FooterSummary {
  if (list.length === 0) {
    const line = t('shell.footer.noGateways');
    return { line1: line, line2: null, line3: null, tone: 'idle', tooltip: line };
  }

  const now = Date.now();
  const isOnline = (g: Gateway) =>
    g.lastSeenAt != null && now - new Date(g.lastSeenAt).getTime() < GATEWAY_ONLINE_THRESHOLD_MS;
  const onlineList = list.filter(isOnline);
  const onlineCount = onlineList.length;
  const total = list.length;

  // Aggregate mesh shape from currently-online gateways only — an offline
  // gateway's last reported counts are stale.
  const totalNodes = onlineList.reduce((sum, g) => sum + (g.nodeCount ?? 0), 0);
  const maxDepth = onlineList.reduce((max, g) => Math.max(max, g.meshDepth ?? 0), 0);

  // Pick a firmware to show: if all online gateways report the same
  // version, show it; otherwise call out the mismatch.
  const firmwareSet = new Set(
    onlineList.map((g) => g.firmware).filter((v): v is string => v != null && v !== ''),
  );
  // Prefixed "gw" so it can't be mistaken for the cloud version line below.
  const firmware =
    firmwareSet.size === 0
      ? null
      : firmwareSet.size === 1
        ? t('shell.footer.gw', { version: Array.from(firmwareSet)[0] as string })
        : t('shell.footer.gw', { version: t('shell.footer.mixed') });

  // Region: same logic — show it when all online gateways agree.
  const regionSet = new Set(
    onlineList.map((g) => g.region).filter((v): v is string => v != null && v !== ''),
  );
  const region =
    regionSet.size === 0
      ? null
      : regionSet.size === 1
        ? (Array.from(regionSet)[0] as string)
        : t('shell.footer.mixed');

  let tone: FooterSummary['tone'];
  let line1: string;
  if (total === 1) {
    const g = list[0]!;
    tone = onlineCount === 1 ? 'ok' : 'err';
    line1 = t(onlineCount === 1 ? 'shell.footer.singleOnline' : 'shell.footer.singleOffline', {
      name: g.name ?? g.code,
    });
  } else {
    tone = onlineCount === total ? 'ok' : onlineCount === 0 ? 'err' : 'warn';
    line1 = t('shell.footer.multi', { online: onlineCount, total });
  }

  const line2 =
    onlineCount > 0 ? t('shell.footer.mesh', { nodes: totalNodes, depth: maxDepth }) : null;
  const line3 =
    firmware && region ? `${firmware} · ${region}` : firmware ? firmware : (region ?? null);

  return {
    line1,
    line2,
    line3: line3 ?? null,
    tone,
    tooltip: [line1, line2, line3].filter(Boolean).join(' — '),
  };
}

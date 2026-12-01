// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute, Outlet, redirect, useRouterState } from '@tanstack/react-router';
import { useTranslation } from 'react-i18next';
import { Sidebar } from '../components/shell/Sidebar.js';
import { Topbar } from '../components/shell/Topbar.js';
import { authClient } from '../lib/auth.js';
import { useRealtimeInvalidate } from '../lib/realtime.js';
import { useSidebarStore } from '../stores/ui.js';

// One operator, no tenants: a valid session is all the guard checks.
export const Route = createFileRoute('/_admin')({
  beforeLoad: async ({ location }) => {
    const { data } = await authClient.getSession();
    if (!data) {
      throw redirect({ to: '/login', search: { redirect: location.href } });
    }
    return { session: data };
  },
  component: AdminLayout,
});

function sectionLabel(segment: string, t: (k: string) => string): string | null {
  switch (segment) {
    case 'gateways':
      return t('nav.gateways');
    case 'pending-claims':
      return t('nav.pendingClaims');
    case 'devices':
      return t('nav.devices');
    case 'join-log':
      return t('nav.joinLog');
    default:
      return null;
  }
}

function AdminLayout() {
  const { t } = useTranslation();
  const pathname = useRouterState({ select: (s) => s.location.pathname });
  const collapsed = useSidebarStore((s) => s.collapsed);
  // Server-side `cache:invalidate` pushes (pending joins, devices).
  useRealtimeInvalidate();

  const segments = pathname.split('/').filter(Boolean);
  const crumbs: string[] = ['OpenNR+'];
  const label = sectionLabel(segments[0] ?? '', t);
  if (label) crumbs.push(label);

  return (
    <div className={`app${collapsed ? ' sidebar-collapsed' : ''}`}>
      <Sidebar />
      <main className="main">
        <Topbar crumbs={crumbs} />
        <Outlet />
      </main>
    </div>
  );
}

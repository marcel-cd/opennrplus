// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute, Outlet, redirect } from '@tanstack/react-router';
import { Sidebar } from '../components/shell/Sidebar.js';
import { authClient } from '../lib/auth.js';
import { useRealtimeInvalidate } from '../lib/realtime.js';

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

function AdminLayout() {
  // Server-side `cache:invalidate` pushes (joins, readings, network).
  useRealtimeInvalidate();
  return (
    <div className="app">
      <Sidebar />
      <main className="main">
        <Outlet />
      </main>
    </div>
  );
}

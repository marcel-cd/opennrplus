// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute, Outlet } from '@tanstack/react-router';
import { LiveMark } from '../components/ui/Live.js';
import { Page, Tabs } from '../components/ui/Page.js';
import { useNetwork, useNetworkSettings } from '../hooks/api/network.js';
import { hex32 } from '../lib/format.js';

export const Route = createFileRoute('/_admin/network')({ component: NetworkLayout });

const TABS = [
  { to: '/network', label: 'Overview', exact: true },
  { to: '/network/mesh', label: 'Mesh' },
  { to: '/network/traffic', label: 'Traffic' },
  { to: '/network/airtime', label: 'Airtime' },
  { to: '/network/settings', label: 'Settings' },
  { to: '/network/security', label: 'Security' },
  { to: '/network/diagnostics', label: 'Diagnostics' },
];

/** The network's tabs (plan 6.3e): everything it does. */
function NetworkLayout() {
  const net = useNetwork().data;
  const conf = useNetworkSettings().data?.gateways[0]?.confName;
  return (
    <Page
      title={`Network ${conf ?? ''}`}
      sub={
        <>
          Network ID <span className="mono">{hex32(net?.networkId)}</span> · configuration version{' '}
          {net?.version ?? '—'} · built with{' '}
          <span className="mono">firmware/conf/{conf ?? '…'}.conf</span>
        </>
      }
      actions={<LiveMark />}
    >
      <Tabs items={TABS} />
      <Outlet />
    </Page>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { JoinLogCard } from '../../components/node/JoinLog.js';
import { JoinPanel } from '../../components/node/JoinPanel.js';
import { RegisteredTable, RegisterForm } from '../../components/node/Registered.js';
import { Card, Page } from '../../components/ui/Page.js';
import { useDevices } from '../../hooks/api/devices.js';
import { useNetworkSettings } from '../../hooks/api/network.js';
import { useRegisteredNodes } from '../../hooks/api/registered-nodes.js';
import { keyValue } from '../../lib/airtime.js';
import { nodeViews } from '../../lib/nodes.js';

/** The three ways in (doc/architecture.org J2) and what came of them (plan 6.3c). */
export function AddNodesPage() {
  const reg = useRegisteredNodes().data ?? [];
  const nodes = nodeViews(useDevices().data, reg);
  const windowS = keyValue(useNetworkSettings().data, 'join.window_s') ?? 120;
  const names = new Map(nodes.filter((n) => n.eui64).map((n) => [n.eui64 as string, n.name]));
  return (
    <Page
      title="Add nodes"
      back={{ to: '/nodes', label: 'Nodes' }}
      sub="No node gets the network's keys without a decision: a button press at the gateway, yours here, or a registration made beforehand."
    >
      <section className="row" aria-label="The three ways in">
        <Card title="At the gateway">
          <p>
            Press the gateway's join button (on the Olimex board: <b>BUT1</b>), then hold the node's
            button for 3 seconds. Being at the gateway is the decision: it is admitted at once.
          </p>
          <span className="hint">
            Open for {Math.round(windowS / 60)} min at that gateway, for one node; works without
            this cloud (<span className="mono">join.window_s</span>).
          </span>
        </Card>
        <Card title="Approve it here">
          <p>
            Open joining below. A new node waits until you approve it, after comparing its key
            fingerprint.
          </p>
          <span className="hint">For a node you have in your hand, anywhere in the network.</span>
        </Card>
        <Card title="Registered beforehand">
          <p>Register the node's public key. It joins without approval whenever joining is open.</p>
          <span className="hint">For series production and lab boards.</span>
        </Card>
      </section>
      <JoinPanel />
      <RegisterForm />
      <RegisteredTable entries={reg} nodes={nodes} />
      <JoinLogCard names={names} />
    </Page>
  );
}

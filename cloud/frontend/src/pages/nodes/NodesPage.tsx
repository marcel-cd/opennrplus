// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { useState } from 'react';
import { NodeStatus } from '../../components/node/NodeStatus.js';
import { ParentLink } from '../../components/node/ParentLink.js';
import { IconPlus } from '../../components/ui/Icons.js';
import { LiveMark } from '../../components/ui/Live.js';
import { Card, Empty, Page } from '../../components/ui/Page.js';
import { useLatestReadings } from '../../hooks/api/device-data.js';
import { useDevices } from '../../hooks/api/devices.js';
import { useNetwork, useNetworkSettings } from '../../hooks/api/network.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { dbm, num, sec, snrDb } from '../../lib/diag.js';
import { ago, hex16, hex32 } from '../../lib/format.js';
import { nodeLiveness } from '../../lib/liveness.js';
import { reportIntervalS } from '../../lib/nodes.js';
import { readingText } from '../../lib/readings.js';

/** Every node of the network (plan 6.3c); the live columns while diagnostics are on. */
export function NodesPage() {
  const devices = useDevices();
  const { on, nodes } = useNetworkModel();
  const latest = useLatestReadings().data ?? [];
  const iv = reportIntervalS(useNetwork().data, useNetworkSettings().data);
  const [q, setQ] = useState('');
  const rows = nodes.filter((n) =>
    `${n.name} ${n.eui64 ?? ''} ${n.reg?.longRdId ?? ''}`.toLowerCase().includes(q.toLowerCase()),
  );

  return (
    <Page
      title="Nodes"
      sub="Every node of the network: how it is connected, how well, what it measures. A node is a DECT NR+ device in the role PT; it connects to a gateway or a router (an FT)."
      actions={
        <>
          <LiveMark />
          <Link to="/nodes/add" className="btn primary">
            <IconPlus />
            Add nodes
          </Link>
        </>
      }
    >
      <div className="form-row">
        <label className="lbl" style={{ flex: '1 1 260px' }}>
          <span>Search</span>
          <input
            className="field"
            type="search"
            placeholder="Name, EUI-64 or Long RD ID"
            value={q}
            onChange={(e) => setQ(e.target.value)}
          />
        </label>
      </div>
      <Card flush>
        {rows.length === 0 ? (
          <Empty title={devices.isLoading ? 'Loading…' : 'No nodes yet'}>
            <p className="hint">
              A node appears here once it has joined. Add nodes shows the ways in.
            </p>
          </Empty>
        ) : (
          <div className="table-wrap">
            <table className="t">
              <thead>
                <tr>
                  <th>Node</th>
                  <th>Status</th>
                  <th>Connected to</th>
                  <th>Radio address</th>
                  <th>Firmware</th>
                  <th>Latest reading</th>
                  <th>Battery</th>
                  {on && <th>Signal ↓ / ↑</th>}
                  {on && <th>Margin</th>}
                  {on && <th>Airtime profile</th>}
                  {on && <th>Hops</th>}
                  <th>Last heard</th>
                </tr>
              </thead>
              <tbody>
                {rows.map((n) => {
                  const r = latest.find((l) => l.deviceId === n.device.id)?.reading;
                  const mac = sec(n.live, 'mac');
                  return (
                    <tr key={n.device.id}>
                      <td>
                        <Link
                          to="/nodes/$nodeId"
                          params={{ nodeId: n.device.id }}
                          style={{ fontWeight: 600 }}
                        >
                          {n.name}
                        </Link>
                        <span className="sub">
                          {n.model} · <span className="mono">{n.eui64 ?? n.device.code}</span>
                        </span>
                      </td>
                      <td>
                        <NodeStatus liveness={nodeLiveness(n, iv)} />
                      </td>
                      <td>
                        {n.up.gateway || n.up.router ? (
                          <ParentLink up={n.up} />
                        ) : (
                          (n.reg?.admittedBy ?? '—')
                        )}
                        {n.up.router && <span className="sub">router</span>}
                      </td>
                      <td className="mono">
                        {hex32(n.reg?.longRdId)}
                        {mac && <span className="sub">short {hex16(num(mac, 'shortId'))}</span>}
                      </td>
                      <td className="mono">{n.device.firmware ?? '—'}</td>
                      <td style={{ whiteSpace: 'nowrap' }}>{readingText(r)}</td>
                      <td>{r?.batteryMv != null ? `${(r.batteryMv / 1000).toFixed(2)} V` : '—'}</td>
                      {on && (
                        <td className="mono">
                          {dbm(n.up.down)} / {dbm(n.up.up)}
                        </td>
                      )}
                      {on && <td>{snrDb(n.up.snr)}</td>}
                      {on && <td>{n.up.profile ?? '—'}</td>}
                      {on && <td>{n.hops ?? '—'}</td>}
                      <td className="hint">{ago(n.device.lastSeenAt)}</td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
        )}
        <div className="foot hint">
          Radio address: the Long RD ID the network gave it at joining, and the Short RD ID it
          picked itself (TS 103 636-4 4.2.3).{' '}
          {on
            ? 'Signal ↓ the node hears its parent, ↑ its parent hears the node; margin: how far above the noise. A router reports its cell, not its children: for a node behind a router, ↑, margin and profile stay empty.'
            : 'Signal, margin, profile and hops show while diagnostics are on.'}
        </div>
      </Card>
    </Page>
  );
}

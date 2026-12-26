// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { AcceptAtGateway } from '../../components/gateway/AcceptAtGateway.js';
import { FoundNotice } from '../../components/gateway/FoundNotice.js';
import { IconPlus } from '../../components/ui/Icons.js';
import { LiveMark } from '../../components/ui/Live.js';
import { Card, Empty, Page, Status } from '../../components/ui/Page.js';
import { useDevices } from '../../hooks/api/devices.js';
import { useDiagnostics } from '../../hooks/api/diagnostics.js';
import { useGateways } from '../../hooks/api/gateways.js';
import { useNetworkSettings } from '../../hooks/api/network.js';
import { useRegisteredNodes } from '../../hooks/api/registered-nodes.js';
import { hostLive, num, radioLive, sec } from '../../lib/diag.js';
import { ago, dur, hex32 } from '../../lib/format.js';
import { waitsToBeAccepted } from '../../lib/gateway-accept.js';
import { gatewayOnline, nodesThrough, nodeViews } from '../../lib/nodes.js';

/** Every gateway of the network. */
export function GatewaysPage() {
  const gateways = useGateways();
  const settings = useNetworkSettings().data;
  const diag = useDiagnostics().data;
  const nodes = nodeViews(useDevices().data, useRegisteredNodes().data);
  const on = !!diag?.on;
  const rows = gateways.data ?? [];
  // Counted by the gateway their data comes through, not the one that admitted them.
  const through = nodesThrough(nodes, rows);
  return (
    <Page
      title="Gateways"
      sub="A gateway is the root of the mesh, the sink: its radio is a DECT NR+ device in the role FT, its host connects it to this cloud."
      actions={
        <>
          <LiveMark />
          <Link to="/gateways/add" className="btn primary">
            <IconPlus />
            Add a gateway
          </Link>
        </>
      }
    >
      <FoundNotice />
      {rows.filter(waitsToBeAccepted).map((g) => (
        <AcceptAtGateway key={g.id} gateway={g} />
      ))}
      <Card flush>
        {rows.length === 0 ? (
          <Empty title={gateways.isLoading ? 'Loading…' : 'No gateway yet'}>
            <p className="hint">
              Add a gateway to start the network: it sends the beacons the nodes look for.
            </p>
          </Empty>
        ) : (
          <div className="table-wrap">
            <table className="t">
              <thead>
                <tr>
                  <th>Gateway</th>
                  <th>Status</th>
                  <th>Nodes</th>
                  <th>Joining</th>
                  <th>Settings file</th>
                  <th>Firmware</th>
                  <th>Up for</th>
                  {on && <th>Channel</th>}
                  {on && <th>Long RD ID</th>}
                  {on && <th>Host ↔ radio</th>}
                  <th>Last heard</th>
                </tr>
              </thead>
              <tbody>
                {rows.map((g) => {
                  const mac = sec(radioLive(diag, g.id), 'mac');
                  const host = sec(hostLive(diag, g.id), 'host');
                  const conf = settings?.gateways.find((x) => x.code === g.code);
                  const j = g.joiningLeftSec ?? 0;
                  return (
                    <tr key={g.id}>
                      <td>
                        <Link
                          to="/gateways/$gatewayId"
                          params={{ gatewayId: g.id }}
                          style={{ fontWeight: 600 }}
                        >
                          {g.name ?? g.code}
                        </Link>
                        <span className="sub mono">{g.code}</span>
                      </td>
                      <td>
                        {gatewayOnline(g) ? (
                          <Status tone="ok">Online</Status>
                        ) : waitsToBeAccepted(g) ? (
                          <Status tone="warn">Waits to be accepted</Status>
                        ) : (
                          <Status tone="err">Offline</Status>
                        )}
                      </td>
                      <td>{through.get(g.id) ?? 0}</td>
                      <td>
                        {j === 0
                          ? 'closed'
                          : j === -1
                            ? 'open until closed'
                            : `open, ${dur(j)} left`}
                      </td>
                      <td className="mono">{conf ? conf.confName : '—'}</td>
                      <td className="mono">{g.firmware ?? '—'}</td>
                      <td>{dur(g.uptimeSec)}</td>
                      {on && <td>{num(mac, 'carrier') ?? '—'}</td>}
                      {on && <td className="mono">{hex32(num(mac, 'longId'))}</td>}
                      {on && (
                        <td>
                          {host
                            ? `link ${num(host, 'linkVersion')}, ${num(host, 'crcErrors')} checksum errors`
                            : '—'}
                        </td>
                      )}
                      <td className="hint">{ago(g.lastSeenAt)}</td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
        )}
        <div className="foot hint">
          A removed gateway loses its certificate; its nodes join another gateway of the network.
          {!on &&
            ' Channel, radio address and the host ↔ radio link show while diagnostics are on.'}
        </div>
      </Card>
    </Page>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { joinText } from '../../components/node/JoinLog.js';
import { IconPlus } from '../../components/ui/Icons.js';
import { Card, Fact, Facts, Hint, Kpi, Page, Status } from '../../components/ui/Page.js';
import { useLatestReadings } from '../../hooks/api/device-data.js';
import { useJoinLog } from '../../hooks/api/join-log.js';
import { useNetwork, useNetworkSettings } from '../../hooks/api/network.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { useProblems } from '../../hooks/useProblems.js';
import { framePlan, reserved, total } from '../../lib/airtime.js';
import { ago, dur, fmtDateTime, hex32, plural } from '../../lib/format.js';
import { gatewayOnline, nodeReporting, reportIntervalS } from '../../lib/nodes.js';

/** The first screen: the network's statistics and information (the user 2026-12-03). */
export function HomePage() {
  const { nodes, gateways } = useNetworkModel();
  const net = useNetwork().data;
  const settings = useNetworkSettings().data;
  const latest = useLatestReadings().data ?? [];
  const log = useJoinLog().data ?? [];
  const problems = useProblems();
  const iv = reportIntervalS(net, settings);
  const plan = framePlan(settings);
  const conf = settings?.gateways[0]?.confName;
  const reporting = nodes.filter((n) => nodeReporting(n.device, iv)).length;
  const online = gateways.filter((g) => gatewayOnline(g.gateway)).length;
  const names = new Map(nodes.filter((n) => n.eui64).map((n) => [n.eui64 as string, n.name]));
  const f = settings?.fixed;
  return (
    <Page
      title="Network overview"
      sub={
        <>
          Network <b>{conf ?? '—'}</b> · Network ID{' '}
          <span className="mono">{hex32(net?.networkId)}</span> · built with{' '}
          <span className="mono">firmware/conf/{conf ?? '…'}.conf</span>
        </>
      }
      actions={
        <Link to="/nodes/add" className="btn primary">
          <IconPlus />
          Add nodes
        </Link>
      }
    >
      {problems.length === 0 ? (
        <section className="banner ok" aria-label="Health">
          <div className="stack" style={{ gap: 0 }}>
            <b>Everything is working</b>
            <span>
              {online} of {plural(gateways.length, 'gateway')} online · {reporting} of{' '}
              {plural(nodes.length, 'node')} reporting · no open problems
            </span>
          </div>
        </section>
      ) : (
        <section className="banner err" aria-label="Health">
          <div className="stack" style={{ gap: 0 }}>
            <b>{plural(problems.length, 'problem')}</b>
            <span>
              {problems
                .slice(0, 3)
                .map((p) => p.title)
                .join(' · ')}{' '}
              — <Link to="/problems">what to check</Link>
            </span>
          </div>
        </section>
      )}

      <section className="grid-kpi" aria-label="Statistics">
        <Kpi
          label="Nodes reporting"
          value={reporting}
          unit={`of ${nodes.length}`}
          hint={`Each sends its readings every ${iv} s.`}
        />
        <Kpi
          label="Readings in 24 h"
          value={latest.reduce((a, l) => a + l.count24h, 0).toLocaleString('en-GB')}
          hint="Temperature, humidity, pressure and battery."
        />
        <Kpi
          label="Air reserved"
          value={plan ? (total(reserved(plan)) * 100).toFixed(1) : '—'}
          unit="%"
          hint={
            <>
              Of the channel, mostly the random access window.{' '}
              <Link to="/network/airtime">Airtime</Link>
            </>
          }
        />
        <Kpi
          label="Radio speed"
          value={f ? `MCS ${f.mcs}` : '—'}
          hint={f ? `Parts of ${f.partLen} subslots; fixed by the settings file.` : undefined}
        />
      </section>

      <div className="row" style={{ alignItems: 'flex-start' }}>
        <div style={{ flex: '2 1 560px', minWidth: 0 }}>
          <Card flush title="Nodes" aside={<Link to="/nodes">All nodes</Link>}>
            <div className="table-wrap">
              <table className="t">
                <thead>
                  <tr>
                    <th>Name</th>
                    <th>Status</th>
                    <th>Latest reading</th>
                    <th>Connected to</th>
                    <th>Updated</th>
                  </tr>
                </thead>
                <tbody>
                  {nodes.map((n) => {
                    const r = latest.find((l) => l.deviceId === n.device.id)?.reading;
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
                          <span className="sub">{n.model}</span>
                        </td>
                        <td>
                          {nodeReporting(n.device, iv) ? (
                            <Status tone="ok">Reporting</Status>
                          ) : (
                            <Status tone="err">Silent</Status>
                          )}
                        </td>
                        <td>
                          {r
                            ? `${r.temperatureC?.toFixed(1) ?? '—'} °C · ${r.humidityPct?.toFixed(1) ?? '—'} % · ${r.pressureHpa?.toFixed(0) ?? '—'} hPa`
                            : '—'}
                        </td>
                        <td>
                          {n.gateway ? (
                            <Link to="/gateways/$gatewayId" params={{ gatewayId: n.gateway.id }}>
                              {n.gateway.name ?? n.gateway.code}
                            </Link>
                          ) : (
                            '—'
                          )}
                        </td>
                        <td className="hint">{ago(n.device.lastSeenAt)}</td>
                      </tr>
                    );
                  })}
                </tbody>
              </table>
            </div>
          </Card>
        </div>
        <div className="stack" style={{ gap: 20 }}>
          {gateways.map((g) => (
            <Card
              key={g.gateway.id}
              title={
                <Link
                  to="/gateways/$gatewayId"
                  params={{ gatewayId: g.gateway.id }}
                  style={{ color: 'var(--text)' }}
                >
                  Gateway {g.gateway.name ?? g.gateway.code}
                </Link>
              }
              aside={
                gatewayOnline(g.gateway) ? (
                  <Status tone="ok">Online</Status>
                ) : (
                  <Status tone="err">Offline</Status>
                )
              }
            >
              <Facts>
                <Fact k="Nodes connected">{g.nodes.length}</Fact>
                <Fact k="Up for">{dur(g.gateway.uptimeSec)}</Fact>
                <Fact k="Settings file">
                  <span className="mono">
                    {settings?.gateways.find((x) => x.code === g.gateway.code)?.confName ?? '—'}
                  </span>
                </Fact>
                <Fact k="Firmware">
                  <span className="mono">{g.gateway.firmware ?? '—'}</span>
                </Fact>
              </Facts>
            </Card>
          ))}
          <Card title="Recent activity">
            <ol className="events">
              {log.slice(0, 4).map((e) => (
                <li key={`${e.gatewayCode}-${e.seq}`}>
                  <time>{fmtDateTime(e.at ?? e.receivedAt)}</time>
                  <span>{joinText(e, names)}</span>
                </li>
              ))}
            </ol>
            {log.length === 0 && <Hint>Nothing yet.</Hint>}
          </Card>
        </div>
      </div>

      <Card title="New to OpenNR+? How it fits together">
        <div className="row">
          <div className="stack" style={{ gap: 4 }}>
            <b>Nodes</b>
            <Hint>
              Small boards with sensors, like the Thingy:91 X. They talk to a gateway by radio (DECT
              NR+, the role PT) and send their readings.
            </Hint>
          </div>
          <div className="stack" style={{ gap: 4 }}>
            <b>Gateways</b>
            <Hint>
              Connect the radio network to this cloud (the role FT). They send the beacons, let new
              nodes join and pass every message on.
            </Hint>
          </div>
          <div className="stack" style={{ gap: 4 }}>
            <b>The network</b>
            <Hint>
              All nodes and gateways that share one Network ID and one settings file. Its settings,
              airtime and security are under Network.
            </Hint>
          </div>
        </div>
      </Card>
    </Page>
  );
}

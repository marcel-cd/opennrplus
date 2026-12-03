// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { WhenLive } from '../../components/ui/Live.js';
import { Card, Fact, Facts, Hint, Kpi } from '../../components/ui/Page.js';
import { useNetwork, useNetworkSettings } from '../../hooks/api/network.js';
import { usePendingClaims } from '../../hooks/api/pending-claims.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { framePlan, keyValue, reserved, total } from '../../lib/airtime.js';
import { num, sec } from '../../lib/diag.js';
import { pct } from '../../lib/format.js';
import { gatewayOnline } from '../../lib/nodes.js';

/** The network at a glance (plan 6.3e). */
export function OverviewTab() {
  const { on, nodes, gateways } = useNetworkModel();
  const settings = useNetworkSettings().data;
  const net = useNetwork().data;
  const waiting = (usePendingClaims().data ?? []).filter((p) => p.claimState === 'pending_admin');
  const plan = framePlan(settings);
  const air = plan ? total(reserved(plan)) : null;
  const deepest = Math.max(0, ...nodes.map((n) => n.hops ?? 0));
  const radio = gateways[0]?.radio;
  const f = settings?.fixed;
  const chosen = num(sec(radio, 'mac'), 'carrier');
  const setCh = net?.channel ?? keyValue(settings, 'radio.channel') ?? 0;
  return (
    <>
      <section className="grid-kpi">
        <Kpi
          label="Gateways online"
          value={gateways.filter((g) => gatewayOnline(g.gateway)).length}
          unit={`of ${gateways.length}`}
        />
        <Kpi
          label="Nodes joined"
          value={nodes.length}
          hint={
            waiting.length ? `${waiting.length} waiting for approval` : 'None waiting for approval'
          }
        />
        <Kpi
          label="Air reserved"
          value={air == null ? '—' : (air * 100).toFixed(1)}
          unit="%"
          hint="The random access window and its answers, the beacons"
        />
        <Kpi
          label="Deepest node"
          value={on && deepest ? deepest : '—'}
          unit={on && deepest ? 'hops' : undefined}
          hint={
            on
              ? deepest <= 1
                ? 'All talk to a gateway directly'
                : 'Through routers'
              : 'Shows while diagnostics are on'
          }
        />
      </section>
      <div className="row">
        <Card title="Who is connected to whom" aside={<Link to="/network/mesh">The mesh</Link>}>
          {gateways.map((g) => (
            <div key={g.gateway.id} className="stack" style={{ gap: 4 }}>
              <span>
                <Link
                  to="/gateways/$gatewayId"
                  params={{ gatewayId: g.gateway.id }}
                  style={{ fontWeight: 600 }}
                >
                  {g.gateway.name ?? g.gateway.code}
                </Link>{' '}
                <Hint>· gateway, the root</Hint>
              </span>
              {g.nodes.map((n) => (
                <span key={n.device.id} style={{ paddingLeft: 20 }}>
                  └{' '}
                  <Link to="/nodes/$nodeId" params={{ nodeId: n.device.id }}>
                    {n.name}
                  </Link>{' '}
                  <Hint>· {n.model}</Hint>
                </span>
              ))}
            </div>
          ))}
          <span className="hint">
            Nodes that pass on others' messages (routers) show as a level of their own once
            multi-hop is built.
          </span>
        </Card>
        <Card title="The radio" hint="What every device of the network uses.">
          <Facts>
            <Fact k="Channel">
              {chosen ?? (setCh ? String(setCh) : 'chosen by the gateway at its start')}
            </Fact>
            <Fact k="Band">{'1 · 1880–1900 MHz'}</Fact>
            <Fact k="Speed">{f ? `MCS ${f.mcs}` : '—'}</Fact>
            <Fact k="Slot length">{f ? `${f.partLen} subslots` : '—'}</Fact>
            <Fact k="Random access window">
              {f && plan ? `${f.door} subslots every ${plan.doorEvery * 10} ms` : '—'}
            </Fact>
            <Fact k="Encryption">{f ? `MAC security mode ${f.security}` : '—'}</Fact>
            <Fact k="Beacons">
              {plan
                ? `cluster every ${plan.clusterMs / 1000} s, network every ${plan.networkMs / 1000} s`
                : '—'}
            </Fact>
            <Fact k="Air reserved">{air == null ? '—' : pct(air, 1)}</Fact>
          </Facts>
        </Card>
      </div>
      <Card flush title="Traffic per node" aside={<Link to="/network/traffic">All counters</Link>}>
        <WhenLive what="Messages and radio blocks per node">
          <div className="table-wrap">
            <table className="t">
              <thead>
                <tr>
                  <th>Node</th>
                  <th className="num">Messages sent</th>
                  <th className="num">Lost</th>
                  <th className="num">Radio blocks</th>
                  <th className="num">Acknowledged</th>
                  <th className="num">Sent again</th>
                  <th className="num">Keep-alives</th>
                </tr>
              </thead>
              <tbody>
                {nodes.map((n) => {
                  const d = sec(n.live, 'data');
                  const m = sec(n.live, 'net');
                  return (
                    <tr key={n.device.id}>
                      <td>
                        <Link to="/nodes/$nodeId" params={{ nodeId: n.device.id }}>
                          {n.name}
                        </Link>
                      </td>
                      <td className="num">{num(m, 'out') ?? '—'}</td>
                      <td className="num">{num(m, 'lost') ?? '—'}</td>
                      <td className="num">{num(d, 'tbs') ?? '—'}</td>
                      <td className="num">{num(d, 'acked') ?? '—'}</td>
                      <td className="num">{num(d, 'retx') ?? '—'}</td>
                      <td className="num">{num(d, 'keepalive') ?? '—'}</td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
          <div className="foot hint">Counted since each device started.</div>
        </WhenLive>
      </Card>
    </>
  );
}

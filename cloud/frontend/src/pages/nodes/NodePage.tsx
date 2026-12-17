// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { LineChart } from '../../components/charts/LineChart.js';
import { NodeActions } from '../../components/node/NodeActions.js';
import { NodeCell } from '../../components/node/NodeCell.js';
import { NodeEvents } from '../../components/node/NodeEvents.js';
import { NodeRadioLink, NodeRouting } from '../../components/node/NodeLink.js';
import { NodeMac, NodeSecurity, NodeTimeSync } from '../../components/node/NodeMac.js';
import { NodeStatusPill } from '../../components/node/NodeStatus.js';
import { NodeSystem, NodeTraffic } from '../../components/node/NodeTraffic.js';
import { ParentLink } from '../../components/node/ParentLink.js';
import type { NodeLiveProps } from '../../components/node/types.js';
import { LiveMark, WhenLive } from '../../components/ui/Live.js';
import { Card, Empty, Fact, Facts, Hint, Kpi, Page } from '../../components/ui/Page.js';
import { useDeviceEvents, useDeviceReadings } from '../../hooks/api/device-data.js';
import { useDevices } from '../../hooks/api/devices.js';
import { useNetwork, useNetworkSettings } from '../../hooks/api/network.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { useNodeLiveness } from '../../hooks/useNodeLiveness.js';
import { ago, fmtDateTime, groupHex, hex32 } from '../../lib/format.js';
import { lastEventText, messageWayText } from '../../lib/node-messages.js';
import { JOIN_HOW, reportIntervalS } from '../../lib/nodes.js';

/** One node: what it measures always, how it is connected while diagnostics are on. */
export function NodePage({ nodeId }: { nodeId: string }) {
  const devices = useDevices();
  const { nodes } = useNetworkModel();
  const net = useNetwork().data;
  const iv = reportIntervalS(net, useNetworkSettings().data);
  const liveness = useNodeLiveness();
  const readings = useDeviceReadings(nodeId).data ?? [];
  const events = useDeviceEvents(nodeId).data ?? [];
  const node = nodes.find((n) => n.device.id === nodeId);
  if (!node) {
    return (
      <Page title="Node" back={{ to: '/nodes', label: 'Nodes' }}>
        <Empty title={devices.isLoading ? 'Loading…' : 'No such node'} />
      </Page>
    );
  }
  const up = node.up;
  const p: NodeLiveProps = {
    node,
    live: node.live,
    child: node.child,
    gateway: node.gateway,
    net,
    up,
    hops: node.hops,
    routes: node.cell != null,
    kids: nodes
      .filter((n) => node.longId != null && n.parent === node.longId)
      .map((n) => ({ id: n.device.id, name: n.name })),
  };
  const last = readings.at(-1);
  const way = messageWayText(node.device);
  const temps = readings.map((r) => r.temperatureC).filter((t): t is number => t != null);

  return (
    <Page
      title={node.name}
      back={{ to: '/nodes', label: 'Nodes' }}
      sub={
        <>
          <NodeStatusPill liveness={liveness(node)} /> {node.model} · EUI-64{' '}
          <span className="mono">{node.eui64 ?? node.device.code}</span>
          {(up.gateway || up.router) && (
            <>
              {' '}
              · connected to <ParentLink up={up} />
              {up.router ? ' (router)' : ''}
            </>
          )}{' '}
          · last heard {ago(node.device.lastSeenAt)}
          {way && ` · last message: ${way}`}
        </>
      }
      actions={
        <>
          <LiveMark />
          <NodeActions device={node.device} name={node.name} />
        </>
      }
    >
      <section className="grid-kpi" aria-label="Latest reading">
        <Kpi
          label="Temperature"
          value={last?.temperatureC?.toFixed(1) ?? '—'}
          unit="°C"
          hint={
            temps.length
              ? `24 h: ${Math.min(...temps).toFixed(1)} to ${Math.max(...temps).toFixed(1)} °C`
              : undefined
          }
        />
        <Kpi
          label="Humidity"
          value={last?.humidityPct?.toFixed(1) ?? '—'}
          unit="%"
          hint="Relative"
        />
        <Kpi
          label="Air pressure"
          value={last?.pressureHpa?.toFixed(0) ?? '—'}
          unit="hPa"
          hint="At the node"
        />
        <Kpi
          label="Battery"
          value={last?.batteryMv != null ? (last.batteryMv / 1000).toFixed(2) : '—'}
          unit="V"
          hint={last?.charging ? 'Charging' : 'Not charging'}
        />
      </section>

      <Card
        title="Temperature, last 24 hours"
        aside={
          <Hint>
            {readings.length} readings, one every {iv} s
          </Hint>
        }
      >
        <div style={{ height: 220 }}>
          {readings.length > 1 ? (
            <LineChart
              rows={readings.map((r) => ({ ts: new Date(r.ts).toISOString(), t: r.temperatureC }))}
              xField="ts"
              yField="t"
              unit="°C"
              minSpan={1}
            />
          ) : (
            <Empty title="No readings in 24 hours" />
          )}
        </div>
      </Card>

      <div className="row">
        <Card title="How it got in" hint="Always known: from its join.">
          <Facts>
            <Fact k="Joined">
              {node.reg?.admittedHow
                ? `${JOIN_HOW[node.reg.admittedHow]}, ${fmtDateTime(node.reg.admittedAt)}`
                : '—'}
            </Fact>
            <Fact k="Through">
              {up.gateway || up.router ? (
                <ParentLink up={up} onTo />
              ) : (
                (node.reg?.admittedBy ?? '—')
              )}
            </Fact>
            <Fact k="Long RD ID">
              <span className="mono">{hex32(node.reg?.longRdId)}</span>
            </Fact>
            <Fact k="Network keys">
              {node.device.keyIndex == null ? '—' : `key index ${node.device.keyIndex}`}
            </Fact>
            <Fact k="Key fingerprint">
              {node.reg?.keyFingerprint ? (
                <span className="mono">{groupHex(node.reg.keyFingerprint)}</span>
              ) : (
                '—'
              )}
            </Fact>
            <Fact k="Firmware">
              {node.device.firmware ? (
                <>
                  <span className="mono">{node.device.firmware}</span>
                  {node.device.firmwareBuild && (
                    <span className="sub">
                      built from <span className="mono">{node.device.firmwareBuild}</span>
                    </span>
                  )}
                </>
              ) : (
                '—'
              )}
            </Fact>
          </Facts>
          <span className="ref">doc/architecture.org J2 (the ways in), K1 (its own key pair)</span>
        </Card>
        <Card
          title="App"
          hint="What runs on top of the stack: the sensor app (TS 103 636-5 CVG endpoint)."
        >
          <Facts>
            <Fact k="Sends">{`a reading every ${iv} s; button and motion at once`}</Fact>
            <Fact k="Receives">{'the LED colour'}</Fact>
            <Fact k="Recent events">{`${events.length} (${events.filter((e) => e.kind === 'button').length} button, ${events.filter((e) => e.kind === 'motion').length} motion)`}</Fact>
            <Fact k="Last event">{lastEventText(events[0])}</Fact>
            <Fact k="Events not confirmed yet">
              {last?.outboxPending != null
                ? `${last.outboxPending} kept at the node${last.outboxLost ? `, ${last.outboxLost} dropped by a full outbox` : ''}`
                : '—'}
            </Fact>
          </Facts>
          <NodeEvents events={events} />
        </Card>
      </div>

      <WhenLive what="Routing, radio link, its children if it routes, MAC state, time sync, security and traffic">
        <div className="row">
          <NodeRouting {...p} />
          {p.routes ? (
            <div className="stack" style={{ gap: 20 }}>
              <NodeRadioLink {...p} />
              <NodeCell {...p} />
            </div>
          ) : (
            <NodeRadioLink {...p} />
          )}
        </div>
        <div className="row">
          <NodeMac {...p} />
          <div className="stack" style={{ gap: 20 }}>
            <NodeTimeSync {...p} />
            <NodeSecurity {...p} />
          </div>
        </div>
        <NodeTraffic {...p} />
        <NodeSystem {...p} />
      </WhenLive>
    </Page>
  );
}

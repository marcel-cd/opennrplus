// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { Card, Hint } from '../../components/ui/Page.js';
import { useChangeDiagnostics, useDiagnostics } from '../../hooks/api/diagnostics.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { ago } from '../../lib/format.js';

const SECTIONS: [string, string, string, string, string][] = [
  [
    'mac',
    '✓',
    '✓',
    '',
    'role, state, addresses, channel; the FT it follows, drift, signal, route cost, its slot and link; key index, MCS, TX power',
  ],
  [
    'macStats',
    '✓',
    '✓',
    '',
    'frames sent and received, errors, beacons, syncs, links lost, random access, answers dropped (late, not waited for, from another FT), associations, wrong MIC, replays',
  ],
  [
    'data',
    '✓',
    '✓',
    '',
    'radio blocks, ACK / NACK, sent again, lost, keep-alives, time corrections',
  ],
  ['net', '✓', '✓', '', 'messages in and out (DLC and CVG), parts, dropped and why'],
  [
    'sync',
    '✓',
    '',
    '',
    'what moves: signal, drift, correction, waiting messages, route cost, FTs heard, uptime, battery',
  ],
  ['system', '✓', '✓', '', 'firmware, modem firmware, reset cause, uptime'],
  [
    'fmap',
    '',
    '✓',
    '',
    'the frame map: beacon area, blocks, the door, the busy subslots of the last scan',
  ],
  [
    'child',
    'a router: one per child',
    'one per node',
    '',
    'each node as its parent sees it: profile, link, slot, last heard, signal, correction',
  ],
  [
    'host',
    '',
    '',
    '✓',
    'uptime, memory, the link to the radio, time sync, MQTT, messages passed on, joining',
  ],
];

/** Diagnostics On / Off, live only (plan 6.3b). */
export function DiagnosticsTab() {
  const d = useDiagnostics().data;
  const change = useChangeDiagnostics();
  const { nodes, gateways } = useNetworkModel();
  const on = !!d?.on;
  const who = [
    ...gateways.flatMap((g) => [
      {
        key: `h${g.gateway.id}`,
        name: `${g.gateway.name ?? g.gateway.code} host`,
        e: g.host,
        to: g.gateway.id,
        gw: true,
      },
      {
        key: `r${g.gateway.id}`,
        name: `${g.gateway.name ?? g.gateway.code} radio`,
        e: g.radio,
        to: g.gateway.id,
        gw: true,
      },
    ]),
    ...nodes.map((n) => ({
      key: n.device.id,
      name: n.name,
      e: n.live,
      to: n.device.id,
      gw: false,
    })),
  ];
  return (
    <>
      <Card live={on}>
        <div className="card-head">
          <div className="titles">
            <h2 style={{ display: 'inline-flex', alignItems: 'center', gap: 8 }}>
              {on && (
                <span
                  style={{ width: 10, height: 10, borderRadius: 5, background: 'var(--accent)' }}
                />
              )}
              Diagnostics are {on ? 'on' : 'off'}
            </h2>
            <Hint>
              A round every {d?.intervalS ?? '—'} s (<Link to="/network/settings">Settings</Link>).
              {on
                ? " Mesh, Traffic, Security and each node's and gateway's page show live values."
                : ' Turned on, every gateway and node reports what it knows every round.'}
            </Hint>
          </div>
          <button
            type="button"
            className={on ? 'btn danger' : 'btn primary'}
            disabled={change.isPending}
            onClick={() => change.mutate({ on: !on })}
          >
            {on ? 'Turn off' : 'Turn on'}
          </button>
        </div>
        <Hint>
          Nothing is stored: turned off, every device stops and the values are gone. On costs
          airtime and battery: about 2 radio blocks per node and round; a battery node gets the
          command at its next listen.
        </Hint>
      </Card>

      {on && (
        <Card
          flush
          title="Who reports, live"
          hint="A device that misses rounds was off the air or its report was lost; the cloud tells it again."
        >
          <div className="table-wrap">
            <table className="t">
              <thead>
                <tr>
                  <th>From</th>
                  <th>Last round</th>
                  <th className="num">Rounds</th>
                  <th>Sections</th>
                </tr>
              </thead>
              <tbody>
                {who.map((w) => (
                  <tr key={w.key}>
                    <td>
                      {w.gw ? (
                        <Link
                          to="/gateways/$gatewayId"
                          params={{ gatewayId: w.to }}
                          style={{ fontWeight: 600 }}
                        >
                          {w.name}
                        </Link>
                      ) : (
                        <Link
                          to="/nodes/$nodeId"
                          params={{ nodeId: w.to }}
                          style={{ fontWeight: 600 }}
                        >
                          {w.name}
                        </Link>
                      )}
                    </td>
                    <td>{w.e ? ago(w.e.at) : <span className="hint">nothing yet</span>}</td>
                    <td className="num">{w.e?.rounds ?? 0}</td>
                    <td className="mono">
                      {w.e
                        ? Object.keys(w.e.sections).join(' ') +
                          (w.e.children.length ? ` child×${w.e.children.length}` : '')
                        : '—'}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          <div className="foot hint">
            A node sends everything in its first round and every 10th, in between only what changed.
          </div>
        </Card>
      )}

      <Card
        flush
        title="What a round contains"
        hint="proto/diagnostics_001.proto · doc/stack/diagnostics.org"
      >
        <div className="table-wrap">
          <table className="t">
            <thead>
              <tr>
                <th>Section</th>
                <th>Node</th>
                <th>Radio</th>
                <th>Host</th>
                <th>What is in it</th>
              </tr>
            </thead>
            <tbody>
              {SECTIONS.map(([s, n, r, h, what]) => (
                <tr key={s}>
                  <td className="mono">{s}</td>
                  <td>{n}</td>
                  <td>{r}</td>
                  <td>{h}</td>
                  <td className="wrap">{what}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>
    </>
  );
}

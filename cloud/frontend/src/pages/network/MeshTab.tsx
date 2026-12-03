// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { LiveOff } from '../../components/ui/Live.js';
import { Card, Hint } from '../../components/ui/Page.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { bool, dbm, num, obj, sec, snrDb, str, ticksUs } from '../../lib/diag.js';
import { frames } from '../../lib/format.js';

/** Who talks to whom, and how well (plan 6.3e); the links live. */
export function MeshTab() {
  const { on, nodes, gateways } = useNetworkModel();
  return (
    <>
      <Card
        title="The mesh"
        hint="Each gateway is the root of its tree; a node hangs from the FT it chose."
      >
        {gateways.map((g) => (
          <div key={g.gateway.id} className="tree">
            <Link
              to="/gateways/$gatewayId"
              params={{ gatewayId: g.gateway.id }}
              className="box root"
            >
              <b>{g.gateway.name ?? g.gateway.code}</b>
              <Hint>
                Gateway · the root
                {on ? ` · channel ${num(sec(g.radio, 'mac'), 'carrier') ?? '—'}` : ''}
              </Hint>
              <Hint>{g.nodes.length} node(s) · route cost 0</Hint>
            </Link>
            {g.nodes.length > 0 && <div className="wire" />}
            <div className="kids">
              {g.nodes.map((n) => (
                <div key={n.device.id} className="kid">
                  <div className="wire" />
                  {on && (
                    <span className="mono hint">
                      ↓ {dbm(num(sec(n.live, 'sync'), 'rssi_2'))} · ↑ {dbm(num(n.child, 'rssi_2'))}{' '}
                      · {snrDb(num(n.child, 'snr'))} margin
                    </span>
                  )}
                  <div className="wire" style={{ height: 12 }} />
                  <Link to="/nodes/$nodeId" params={{ nodeId: n.device.id }} className="box">
                    <b>{n.name}</b>
                    <Hint>{n.model}</Hint>
                    {on && (
                      <Hint>
                        {str(n.child, 'policy') ?? '—'} · {n.hops ?? '—'} hop(s)
                      </Hint>
                    )}
                  </Link>
                </div>
              ))}
            </div>
          </div>
        ))}
        {on && (
          <Hint>
            ↓ the node hears the gateway · ↑ the gateway hears the node · margin: how far the signal
            is above the noise
          </Hint>
        )}
      </Card>
      <Card flush title="Every link">
        {!on ? (
          <div style={{ padding: '0 20px 16px' }}>
            <LiveOff what="Signal, margin, time sync and clock drift of each link" />
          </div>
        ) : (
          <>
            <div className="table-wrap">
              <table className="t">
                <thead>
                  <tr>
                    <th>Node</th>
                    <th>Connected to</th>
                    <th>Hops</th>
                    <th>Signal ↓ / ↑</th>
                    <th>Margin</th>
                    <th>How it uses the air</th>
                    <th>Time sync</th>
                    <th>Clock drift</th>
                    <th>Last heard by its FT</th>
                  </tr>
                </thead>
                <tbody>
                  {nodes.map((n) => {
                    const mac = sec(n.live, 'mac');
                    const sync = sec(n.live, 'sync');
                    const alloc = obj(mac, 'alloc');
                    const always = bool(obj(mac, 'link'), 'alwaysListen');
                    const rep = num(alloc, 'repeat');
                    const t2 = bool(mac, 't2Only') || bool(mac, 't2Valid');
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
                        </td>
                        <td>{n.gateway?.name ?? n.gateway?.code ?? '—'}</td>
                        <td>{n.hops ?? '—'}</td>
                        <td className="mono">
                          {dbm(num(sync, 'rssi_2'))} / {dbm(num(n.child, 'rssi_2'))}
                        </td>
                        <td>{snrDb(num(n.child, 'snr'))}</td>
                        <td>
                          {always
                            ? 'random access, always listening'
                            : rep
                              ? `own slot every ${frames(rep)}, listens every ${num(alloc, 'listenEvery')}`
                              : '—'}
                        </td>
                        <td>
                          {t2 ? (
                            <>
                              by acknowledgement
                              <span className="sub">
                                last {ticksUs(num(sync, 't2Corr'))}, max{' '}
                                {ticksUs(num(sync, 't2Max'))}
                              </span>
                            </>
                          ) : (
                            'by beacon'
                          )}
                        </td>
                        <td className="mono">{num(sync, 'driftPpb') ?? '—'} ppb</td>
                        <td className="hint">
                          {num(n.child, 'lastSeenMs') == null
                            ? '—'
                            : `${((num(n.child, 'lastSeenMs') ?? 0) / 1000).toFixed(0)} s ago`}
                        </td>
                      </tr>
                    );
                  })}
                </tbody>
              </table>
            </div>
            <div className="foot hint">
              Margin above 10 dB is comfortable at MCS 3. Clock drift: how far the node's crystal
              runs from the gateway's; the radio corrects it.
            </div>
          </>
        )}
      </Card>
      {on && (
        <Card title="What the nodes hear">
          {nodes.map((n) => (
            <span key={n.device.id}>
              {n.name}: {num(sec(n.live, 'sync'), 'candidates') ?? '—'} FT(s) of this network in its
              last search.
            </span>
          ))}
          <Hint>
            With more gateways or routers, this lists who could take over if a link breaks.
          </Hint>
        </Card>
      )}
    </>
  );
}

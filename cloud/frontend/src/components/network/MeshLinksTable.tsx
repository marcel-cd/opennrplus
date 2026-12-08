// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { bool, dbm, num, obj, sec, snrDb, ticksUs } from '../../lib/diag.js';
import { frames } from '../../lib/format.js';
import type { NodeModel } from '../../lib/network-model.js';
import { ParentLink } from '../node/ParentLink.js';

/** How a node uses the air: its slot, or random access while always listening. */
function airUse(n: NodeModel): string {
  const mac = sec(n.live, 'mac');
  const alloc = obj(mac, 'alloc');
  const rep = num(alloc, 'repeat');
  if (bool(obj(mac, 'link'), 'alwaysListen')) return 'random access, always listening';
  return rep ? `own slot every ${frames(rep)}, listens every ${num(alloc, 'listenEvery')}` : '—';
}

/** Every node's link to its parent, live (plan 6.3e). */
export function MeshLinksTable({ nodes }: { nodes: NodeModel[] }) {
  return (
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
            const t2 = bool(mac, 't2Only') || bool(mac, 't2Valid');
            const seen = n.up.lastSeenMs;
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
                <td>
                  <ParentLink up={n.up} />
                  {n.up.router && <span className="sub">router</span>}
                </td>
                <td>{n.hops ?? '—'}</td>
                <td className="mono">
                  {dbm(n.up.down)} / {dbm(n.up.up)}
                </td>
                <td>{snrDb(n.up.snr)}</td>
                <td>{airUse(n)}</td>
                <td>
                  {t2 ? (
                    <>
                      by acknowledgement
                      <span className="sub">
                        last {ticksUs(num(sync, 't2Corr'))}, max {ticksUs(num(sync, 't2Max'))}
                      </span>
                    </>
                  ) : (
                    'by beacon'
                  )}
                </td>
                <td className="mono">{num(sync, 'driftPpb') ?? '—'} ppb</td>
                <td className="hint">{seen == null ? '—' : `${(seen / 1000).toFixed(0)} s ago`}</td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </div>
  );
}

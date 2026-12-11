// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { bool, dbm, num, obj, sec, snrDb, ticksUs } from '../../lib/diag.js';
import { frames } from '../../lib/format.js';
import type { NodeModel } from '../../lib/network-model.js';
import { ParentLink } from '../node/ParentLink.js';

/**
 * How a node uses the air: its slot and how it listens, as it reports
 * them — without a round of its own as its parent has them.
 */
function airUse(n: NodeModel): string {
  const mac = sec(n.live, 'mac');
  const alloc = obj(mac, 'alloc') ?? obj(n.up.child, 'alloc');
  const rep = num(alloc, 'repeat');
  const slot = rep ? `own slot every ${frames(rep)}` : null;
  if (bool(obj(mac, 'link') ?? obj(n.up.child, 'link'), 'alwaysListen'))
    return `${slot ?? 'random access'}, always listening`;
  return slot ? `${slot}, listens every ${num(alloc, 'listenEvery')}` : '—';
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
            const drift = num(sync, 'driftPpb');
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
                  {!n.live && <span className="sub">sends no diagnostics</span>}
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
                  {!n.live ? (
                    '—'
                  ) : t2 ? (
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
                <td className="mono">{drift == null ? '—' : `${drift} ppb`}</td>
                <td className="hint">{seen == null ? '—' : `${(seen / 1000).toFixed(0)} s ago`}</td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </div>
  );
}

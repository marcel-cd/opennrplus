// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import type { NodeModel } from '../../hooks/useNetworkModel.js';
import { dbm, num, sec, snrDb, str } from '../../lib/diag.js';
import { Hint } from '../ui/Page.js';

/**
 * The nodes hanging from one FT (a gateway's sink or a router, plan 4.5g),
 * each with its own below it when it routes. `under`: its Long RD ID;
 * `orphans`: nodes whose parent is not known (diagnostics off) — under
 * their gateway, as before.
 */
export function MeshKids({
  under,
  nodes,
  orphans = [],
  on,
  depth = 0,
}: {
  under: number | null;
  nodes: NodeModel[];
  orphans?: NodeModel[];
  on: boolean;
  depth?: number;
}) {
  const kids = [
    ...nodes.filter((n) => under != null && n.parent === under),
    ...orphans.filter((n) => n.parent == null),
  ];
  if (!kids.length || depth > 8) return null;
  return (
    <>
      <div className="wire" />
      <div className="kids">
        {kids.map((n) => (
          <div key={n.device.id} className="kid">
            <div className="wire" />
            {on && (
              <span className="mono hint">
                ↓ {dbm(num(sec(n.live, 'sync'), 'rssi_2'))}
                {n.child
                  ? ` · ↑ ${dbm(num(n.child, 'rssi_2'))} · ${snrDb(num(n.child, 'snr'))} margin`
                  : ''}
              </span>
            )}
            <div className="wire" style={{ height: 12 }} />
            <Link to="/nodes/$nodeId" params={{ nodeId: n.device.id }} className="box">
              <b>{n.name}</b>
              <Hint>{n.model}</Hint>
              {on && (
                <Hint>
                  {str(n.child, 'policy') ?? (n.cell ? 'router' : '—')} · {n.hops ?? '—'} hop(s)
                </Hint>
              )}
              {on && n.cell && (
                <Hint>
                  Router · {num(n.cell, 'children') ?? 0} child(ren) · channel{' '}
                  {num(n.cell, 'carrier') ?? '—'}
                </Hint>
              )}
            </Link>
            {n.cell && <MeshKids under={n.longId} nodes={nodes} on={on} depth={depth + 1} />}
          </div>
        ))}
      </div>
    </>
  );
}

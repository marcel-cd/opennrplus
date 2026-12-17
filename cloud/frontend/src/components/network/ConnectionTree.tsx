// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { type MeshVertex, meshGraph } from '../../lib/mesh-graph.js';
import type { NetworkModel } from '../../lib/network-model.js';
import { Hint } from '../ui/Page.js';

/** One vertex and, indented below it, the ones that hang from it. */
function Branch({
  v,
  kids,
  depth,
  channel,
}: {
  v: MeshVertex;
  kids: Map<string | null, MeshVertex[]>;
  depth: number;
  channel: Map<string, number | null>;
}) {
  const below = kids.get(v.id) ?? [];
  const ch = channel.get(v.id);
  return (
    <>
      <span style={{ paddingLeft: depth * 20 }}>
        {depth > 0 && '└ '}
        {v.gw ? (
          <Link
            to="/gateways/$gatewayId"
            params={{ gatewayId: v.gw.gateway.id }}
            style={{ fontWeight: 600 }}
          >
            {v.gw.gateway.name ?? v.gw.gateway.code}
          </Link>
        ) : v.node ? (
          <Link to="/nodes/$nodeId" params={{ nodeId: v.node.device.id }}>
            {v.node.name}
          </Link>
        ) : null}{' '}
        <Hint>
          ·{' '}
          {v.kind === 'gateway'
            ? 'gateway, the root'
            : v.kind === 'router'
              ? 'router'
              : v.node?.model}
          {v.kind !== 'leaf' && ch ? ` · channel ${ch}` : ''}
        </Hint>
      </span>
      {below.map((k) => (
        <Branch key={k.id} v={k} kids={kids} depth={depth + 1} channel={channel} />
      ))}
    </>
  );
}

/** Who hangs from whom: each gateway's tree, routers with their own level. */
export function ConnectionTree({
  model,
}: {
  model: Pick<NetworkModel, 'nodes' | 'gateways' | 'on'>;
}) {
  const g = meshGraph(model);
  const kids = new Map<string | null, MeshVertex[]>();
  for (const v of g.vertices) kids.set(v.parentId, [...(kids.get(v.parentId) ?? []), v]);
  const channel = new Map(g.cells.map((c) => [c.ftId, c.channel]));
  return (
    <>
      {(kids.get(null) ?? []).map((root) => (
        <div key={root.id} className="stack" style={{ gap: 4 }}>
          <Branch v={root} kids={kids} depth={0} channel={channel} />
        </div>
      ))}
      {!model.on && (
        <span className="hint">
          Without diagnostics every node shows under the gateway its data comes through; who hangs
          from a router shows while they are on.
        </span>
      )}
    </>
  );
}

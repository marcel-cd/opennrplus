// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import type { Liveness } from '../../lib/liveness.js';
import type { MeshVertex } from '../../lib/mesh-graph.js';
import { roleOf, vertexFacts, vertexName } from '../../lib/mesh-text.js';
import { MeshFacts } from './MeshFacts.js';

/** The clicked gateway or node: every fact, and the way to its page. */
export function MeshPanel({
  v,
  on,
  liveness,
  onClose,
}: {
  v: MeshVertex;
  on: boolean;
  liveness: Liveness | null;
  onClose: () => void;
}) {
  const name = vertexName(v);
  return (
    <aside className="mesh-panel" aria-label={name}>
      <div className="mesh-panel-head">
        <div className="titles">
          <span className={`mesh-role ${v.kind}`}>{roleOf(v)}</span>
          <h3>{name}</h3>
          {v.node && <span className="hint">{v.node.model}</span>}
        </div>
        <button type="button" className="btn small" onClick={onClose} aria-label="Close">
          ×
        </button>
      </div>
      <MeshFacts facts={vertexFacts(v, on, liveness)} />
      {v.node && (
        <Link to="/nodes/$nodeId" params={{ nodeId: v.node.device.id }} className="btn small">
          Open its page
        </Link>
      )}
      {v.gw && (
        <Link
          to="/gateways/$gatewayId"
          params={{ gatewayId: v.gw.gateway.id }}
          className="btn small"
        >
          Open its page
        </Link>
      )}
    </aside>
  );
}

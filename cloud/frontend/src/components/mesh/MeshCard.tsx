// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Handle, type NodeProps, NodeToolbar, Position } from '@xyflow/react';
import { plural } from '../../lib/format.js';
import type { CardNode } from '../../lib/mesh-flow.js';
import { detailOf, LIVENESS_TEXT, roleOf, vertexFacts, vertexName } from '../../lib/mesh-text.js';
import { gatewayOnline } from '../../lib/nodes.js';
import { LIVENESS } from '../node/NodeStatus.js';
import { Status, type Tone } from '../ui/Page.js';
import { MeshFacts } from './MeshFacts.js';

/** A gateway's or a node's card in the mesh; its key facts on hover. */
export function MeshCard({ data, selected }: NodeProps<CardNode>) {
  const { v, on, liveness, muted, hover } = data;
  let status: { label: string; tone: Tone } | null = null;
  if (v.gw) {
    status = gatewayOnline(v.gw.gateway)
      ? { label: 'Online', tone: 'ok' }
      : { label: 'Offline', tone: 'err' };
  } else if (liveness) {
    status = { label: LIVENESS_TEXT[liveness], tone: LIVENESS[liveness].tone };
  }
  const hops = v.node?.hops;
  return (
    <div className={`mesh-card ${v.kind}${muted ? ' muted' : ''}${selected ? ' sel' : ''}`}>
      <Handle type="target" position={Position.Top} isConnectable={false} className="mesh-handle" />
      <div className="mesh-card-top">
        <span className={`mesh-role ${v.kind}`}>{roleOf(v)}</span>
        {hops != null && <span className="mesh-hops">{plural(hops, 'hop')}</span>}
      </div>
      <b className="mesh-name">{vertexName(v)}</b>
      <span className="mesh-detail">{detailOf(v, on)}</span>
      {status && <Status tone={status.tone}>{status.label}</Status>}
      <Handle
        type="source"
        position={Position.Bottom}
        isConnectable={false}
        className="mesh-handle"
      />
      <NodeToolbar isVisible={hover && !selected} position={Position.Right} offset={12}>
        <div className="mesh-tip">
          <MeshFacts facts={vertexFacts(v, on, liveness).slice(0, 6)} />
        </div>
      </NodeToolbar>
    </div>
  );
}

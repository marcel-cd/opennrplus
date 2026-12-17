// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { BaseEdge, EdgeLabelRenderer, type EdgeProps, getBezierPath } from '@xyflow/react';
import type { LinkEdge } from '../../lib/mesh-flow.js';

/**
 * A link from parent to child: its class (by margin) in stroke and width,
 * a short label in words too; the values in full on hover (the link's, as
 * React Flow tracks it, or the label's own).
 */
export function MeshLink(p: EdgeProps<LinkEdge>) {
  const [path, x, y] = getBezierPath(p);
  const d = p.data;
  const m = d?.margin ?? 'unknown';
  const open = !!d?.hover;
  return (
    <>
      <BaseEdge path={path} className={`mesh-link ${m}`} interactionWidth={18} />
      {d && (d.label || open) && (
        <EdgeLabelRenderer>
          <div
            className={`mesh-link-label ${m}${open ? ' open' : ''} nodrag nopan`}
            style={{ transform: `translate(-50%, -50%) translate(${x}px, ${y}px)` }}
          >
            {d.label && <span className="short">{d.label}</span>}
            <span className="full">{d.tip}</span>
          </div>
        </EdgeLabelRenderer>
      )}
    </>
  );
}

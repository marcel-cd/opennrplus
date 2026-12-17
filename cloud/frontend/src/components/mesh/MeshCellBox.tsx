// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { NodeProps } from '@xyflow/react';
import type { CellNode } from '../../lib/mesh-flow.js';

/** A cell's soft background behind its FT and the nodes it serves, with its channel. */
export function MeshCellBox({ data }: NodeProps<CellNode>) {
  return (
    <div className={`mesh-cell ${data.gateway ? 'gw' : 'router'}`}>
      <span className="mesh-cell-label">{data.label}</span>
    </div>
  );
}

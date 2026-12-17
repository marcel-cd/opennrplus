// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Edge, Node } from '@xyflow/react';
import type { Liveness } from './liveness.js';
import type { MeshGraph, MeshVertex } from './mesh-graph.js';
import { CARD_H, CARD_W, type MeshLayout } from './mesh-layout.js';
import { cellLabel, linkLabel, linkTip, vertexName } from './mesh-text.js';
import type { NodeModel } from './network-model.js';
import { type Margin, marginOf } from './uplink.js';

/** The mesh as React Flow's nodes and edges: cards, cells behind them, links. */

export type CardData = {
  v: MeshVertex;
  on: boolean;
  liveness: Liveness | null;
  /** Offline, or no parent known while diagnostics run. */
  muted: boolean;
  /** The pointer is on it: its facts show. */
  hover: boolean;
};
export type CellData = { label: string; gateway: boolean };
export type LinkData = {
  /** 'assumed': its parent is not known. */
  margin: Margin | 'assumed';
  label: string | null;
  tip: string;
  hover: boolean;
};

export type CardNode = Node<CardData, 'card'>;
export type CellNode = Node<CellData, 'cell'>;
export type LinkEdge = Edge<LinkData, 'link'>;

export interface MeshFlowOptions {
  on: boolean;
  liveness: (n: NodeModel) => Liveness;
  selected: string | null;
  /** The card or link under the pointer. */
  hover?: string | null;
}

export function meshFlow(
  g: MeshGraph,
  l: MeshLayout,
  o: MeshFlowOptions,
): { nodes: (CardNode | CellNode)[]; edges: LinkEdge[] } {
  const cells: CellNode[] = g.cells.flatMap((c) => {
    const box = l.cells.get(c.ftId);
    const ft = g.vertices.find((v) => v.id === c.ftId);
    if (!box || !ft) return [];
    return [
      {
        id: `cell:${c.ftId}`,
        type: 'cell',
        position: { x: box.x, y: box.y },
        width: box.w,
        height: box.h,
        data: { label: cellLabel(ft), gateway: ft.kind === 'gateway' },
        selectable: false,
        draggable: false,
        focusable: false,
        zIndex: -1,
        className: 'mesh-cell-node',
      },
    ];
  });
  const cards: CardNode[] = g.vertices.flatMap((v) => {
    const p = l.pos.get(v.id);
    if (!p) return [];
    const liveness = v.node ? o.liveness(v.node) : null;
    return [
      {
        id: v.id,
        type: 'card',
        position: p,
        width: CARD_W,
        height: CARD_H,
        data: {
          v,
          on: o.on,
          liveness,
          muted: liveness === 'offline' || (o.on && v.link === 'assumed'),
          hover: v.id === o.hover,
        },
        selected: v.id === o.selected,
        draggable: false,
        ariaLabel: `${v.kind === 'gateway' ? 'Gateway' : 'Node'} ${vertexName(v)}`,
      },
    ];
  });
  const edges: LinkEdge[] = g.vertices.flatMap((v) => {
    if (!v.parentId) return [];
    return [
      {
        id: `link:${v.id}`,
        type: 'link',
        source: v.parentId,
        target: v.id,
        selectable: false,
        data: {
          margin: v.link === 'live' ? marginOf(v.node?.up.snr ?? null) : 'assumed',
          label: linkLabel(v),
          tip: linkTip(v),
          hover: `link:${v.id}` === o.hover,
        },
      },
    ];
  });
  return { nodes: [...cells, ...cards], edges };
}

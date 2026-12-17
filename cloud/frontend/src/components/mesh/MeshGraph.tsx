// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import '@xyflow/react/dist/style.css';
import {
  Background,
  BackgroundVariant,
  Controls,
  type EdgeTypes,
  type FitViewOptions,
  type NodeTypes,
  ReactFlow,
  useReactFlow,
  useViewportStore,
} from '@xyflow/react';
import { type CSSProperties, type RefObject, useEffect, useRef, useState } from 'react';
import type { Liveness } from '../../lib/liveness.js';
import { meshFlow } from '../../lib/mesh-flow.js';
import { meshGraph, meshKey } from '../../lib/mesh-graph.js';
import { layoutMesh, type MeshLayout } from '../../lib/mesh-layout.js';
import type { NetworkModel, NodeModel } from '../../lib/network-model.js';
import { MeshCard } from './MeshCard.js';
import { MeshCellBox } from './MeshCellBox.js';
import { MeshLink } from './MeshLink.js';
import { MeshPanel } from './MeshPanel.js';

const nodeTypes = { card: MeshCard, cell: MeshCellBox } satisfies NodeTypes;
const edgeTypes = { link: MeshLink } satisfies EdgeTypes;
// Room around the drawing; on the left for the zoom buttons.
const PAD = { top: '20px', right: '20px', bottom: '20px', left: '56px' } as const;
/** The fit button: all of it. */
const FIT_ALL: FitViewOptions = { padding: PAD, maxZoom: 1 };
/** The automatic fit: all of it while it stays readable, else its middle. */
const FIT: FitViewOptions = { ...FIT_ALL, minZoom: 0.5 };

/**
 * The mesh as an interactive graph (React Flow): pan, zoom, hover for a
 * card's facts, click for all of them. The layout is computed again only
 * when the topology changes; the values update in place.
 */
export function MeshGraph({
  model,
  liveness,
}: {
  model: NetworkModel;
  liveness: (n: NodeModel) => Liveness;
}) {
  const graph = meshGraph(model);
  const key = meshKey(graph);
  const cache = useRef<{ key: string; layout: MeshLayout } | null>(null);
  if (cache.current?.key !== key) cache.current = { key, layout: layoutMesh(graph) };
  const [selected, setSelected] = useState<string | null>(null);
  const [hover, setHover] = useState<string | null>(null);
  // The view was moved by hand: a new topology does not fit it again.
  const moved = useRef(false);
  const flow = meshFlow(graph, cache.current.layout, { on: model.on, liveness, selected, hover });
  const sel = graph.vertices.find((v) => v.id === selected);
  return (
    <div
      className="mesh"
      style={{ '--mesh-h': `${cache.current.layout.size.h + 72}px` } as CSSProperties}
    >
      <ReactFlow
        className="mesh-flow"
        nodes={flow.nodes}
        edges={flow.edges}
        nodeTypes={nodeTypes}
        edgeTypes={edgeTypes}
        fitView
        fitViewOptions={FIT}
        minZoom={0.2}
        maxZoom={2}
        nodesDraggable={false}
        nodesConnectable={false}
        edgesFocusable={false}
        // A selected card stays at its level: its link not over the labels.
        elevateNodesOnSelect={false}
        // The page scrolls on; Ctrl + scroll or a pinch zooms.
        zoomOnScroll={false}
        preventScrolling={false}
        onNodeClick={(_, n) => n.type === 'card' && setSelected(n.id)}
        onPaneClick={() => setSelected(null)}
        onNodeMouseEnter={(_, n) => setHover(n.id)}
        onNodeMouseLeave={() => setHover(null)}
        onEdgeMouseEnter={(_, e) => setHover(e.id)}
        onEdgeMouseLeave={() => setHover(null)}
        onMoveStart={(e) => {
          if (e) moved.current = true;
        }}
      >
        <Background variant={BackgroundVariant.Dots} gap={22} size={1.2} />
        <Controls
          showInteractive={false}
          fitViewOptions={FIT_ALL}
          onFitView={() => {
            moved.current = false;
          }}
        />
        <FitOnChange topo={key} moved={moved} />
      </ReactFlow>
      {sel && (
        <MeshPanel
          v={sel}
          on={model.on}
          liveness={sel.node ? liveness(sel.node) : null}
          onClose={() => setSelected(null)}
        />
      )}
    </div>
  );
}

/**
 * Fits the view again when the topology or the canvas size changes (the
 * canvas follows the drawing's height), unless it was moved by hand.
 */
function FitOnChange({ topo, moved }: { topo: string; moved: RefObject<boolean> }) {
  const { fitView } = useReactFlow();
  const size = useViewportStore((s) => `${s.width}x${s.height}`);
  const last = useRef(`${topo}|${size}`);
  useEffect(() => {
    const k = `${topo}|${size}`;
    if (last.current === k) return;
    last.current = k;
    if (moved.current) return;
    const id = requestAnimationFrame(() => {
      void fitView({ ...FIT, duration: 200 });
    });
    return () => cancelAnimationFrame(id);
  }, [topo, size, moved, fitView]);
  return null;
}

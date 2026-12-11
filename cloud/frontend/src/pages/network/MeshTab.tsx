// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { MeshGraph } from '../../components/mesh/MeshGraph.js';
import { MeshLegend } from '../../components/mesh/MeshLegend.js';
import { MeshOffNote } from '../../components/mesh/MeshOffNote.js';
import { MeshLinksTable } from '../../components/network/MeshLinksTable.js';
import { LiveOff } from '../../components/ui/Live.js';
import { Card, Hint } from '../../components/ui/Page.js';
import { useNetwork, useNetworkSettings } from '../../hooks/api/network.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { num, sec } from '../../lib/diag.js';
import { plural } from '../../lib/format.js';
import { nodeLiveness } from '../../lib/liveness.js';
import { meshGraph } from '../../lib/mesh-graph.js';
import { reportIntervalS } from '../../lib/nodes.js';

/** Who hangs from whom, and how well (plan 6.3e); the links live. */
export function MeshTab() {
  const model = useNetworkModel();
  const { on, nodes } = model;
  const iv = reportIntervalS(useNetwork().data, useNetworkSettings().data);
  const unplaced = meshGraph(model).unplaced;
  return (
    <>
      <Card
        title="The mesh"
        hint="Each gateway is the root of its tree; a node hangs from the FT it chose — the gateway or a router, which runs a cell of its own. Drag to move, Ctrl + scroll or pinch to zoom; hover or click a card for its facts."
      >
        {!on && <MeshOffNote />}
        <MeshGraph model={model} liveness={(n) => nodeLiveness(n, iv)} />
        <MeshLegend on={on} />
        {on && (
          <Hint>
            ↓ the node hears its parent · ↑ its parent hears the node · margin: how far the signal
            is above the noise; above 10 dB is comfortable at MCS 3.
          </Hint>
        )}
        {unplaced.length > 0 && (
          <Hint>Not drawn, no gateway known: {unplaced.map((n) => n.name).join(', ')}.</Hint>
        )}
      </Card>
      <Card flush title="Every link">
        {!on ? (
          <div style={{ padding: '0 20px 16px' }}>
            <LiveOff what="Signal, margin, time sync and clock drift of each link" />
          </div>
        ) : (
          <>
            <MeshLinksTable nodes={nodes} />
            <div className="foot hint">
              Margin above 10 dB is comfortable at MCS 3. Clock drift: how far the node's crystal
              runs from its parent's; the radio corrects it. A node that sends no diagnostics (an
              app without them) shows what its parent measures.
            </div>
          </>
        )}
      </Card>
      {on && (
        <Card title="What the nodes hear">
          {nodes.map((n) => (
            <span key={n.device.id}>
              {n.name}: {plural(num(sec(n.live, 'sync'), 'candidates') ?? 0, 'FT')} of this network
              in its last search.
            </span>
          ))}
          <Hint>
            With more gateways or routers, this lists who could take over if a link breaks.
          </Hint>
        </Card>
      )}
    </>
  );
}

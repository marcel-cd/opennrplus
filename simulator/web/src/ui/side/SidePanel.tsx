// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Beside the map: the parts of the scenario, one at a time.

import type { NodeResult } from '../../run/events';
import type { Live } from '../../run/live';
import { Tabs } from '../controls';
import type { ScenarioState } from '../useScenario';
import { KindsPanel } from './KindsPanel';
import { NodePanel } from './NodePanel';
import { SettingsPanel } from './SettingsPanel';
import { StepsPanel } from './StepsPanel';
import { WorldPanel } from './WorldPanel';

export type SideTab = 'node' | 'world' | 'kinds' | 'settings' | 'run';

const TABS: readonly { id: SideTab; label: string }[] = [
  { id: 'node', label: 'Nodes' },
  { id: 'world', label: 'World' },
  { id: 'kinds', label: 'Kinds' },
  { id: 'settings', label: 'Settings' },
  { id: 'run', label: 'The run' },
];

interface Props {
  s: ScenarioState;
  tab: SideTab;
  setTab: (t: SideTab) => void;
  selected: string | null;
  onSelect: (name: string | null) => void;
  live: Live | null;
  result: NodeResult | undefined;
  channels: number[];
}

export function SidePanel(p: Props) {
  return (
    <aside className="side card" aria-label="The scenario">
      <Tabs
        label="Parts of the scenario"
        tabs={TABS}
        value={p.tab}
        onChange={p.setTab}
        idPrefix="side"
      />
      <div
        role="tabpanel"
        id="side-panel"
        aria-labelledby={`side-tab-${p.tab}`}
        className="side-panel"
      >
        {p.tab === 'node' ? (
          <NodePanel
            s={p.s}
            selected={p.selected}
            onSelect={p.onSelect}
            live={p.live}
            result={p.result}
          />
        ) : null}
        {p.tab === 'world' ? <WorldPanel s={p.s} /> : null}
        {p.tab === 'kinds' ? <KindsPanel s={p.s} /> : null}
        {p.tab === 'settings' ? <SettingsPanel s={p.s} /> : null}
        {p.tab === 'run' ? <StepsPanel s={p.s} channels={p.channels} /> : null}
      </div>
    </aside>
  );
}

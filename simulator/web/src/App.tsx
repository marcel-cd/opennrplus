// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The simulator in the browser (doc/simulator/web.org): one scenario's
// text behind the map and the panels that edit it, a run of it in a
// worker, its results, the runs kept and compared.

import { useCallback, useMemo, useRef, useState } from 'react';
import { type RunRecord, useRun } from './run/useRun';
import { addNode, moveNode, removeNode } from './scenario/edit-nodes';
import { read } from './scenario/model';
import { battery, freeName, kinds, nodes } from './scenario/query';
import { Tabs } from './ui/controls';
import { nameOf, readScenario } from './ui/files';
import { Header } from './ui/Header';
import { type AddChoice, Legend, MapBar } from './ui/map/MapBar';
import { MapView } from './ui/map/MapView';
import type { MapNode } from './ui/map/types';
import { RunBar } from './ui/RunBar';
import { ResultsView } from './ui/results/ResultsView';
import { RunsView } from './ui/runs/RunsView';
import { SidePanel, type SideTab } from './ui/side/SidePanel';
import { TextView } from './ui/TextView';
import { useDropFile, usePageKeys } from './ui/usePageEvents';
import { useScenario } from './ui/useScenario';
import { kindLabel } from './ui/words';

type LowerTab = 'results' | 'text' | 'runs';

export function App() {
  const s = useScenario();
  const [runs, setRunsState] = useState<RunRecord[]>([]);
  const runsRef = useRef<RunRecord[]>([]);
  const setRuns = (rs: RunRecord[]) => {
    runsRef.current = rs;
    setRunsState(rs);
  };
  const [pick, setPick] = useState<[number | null, number | null]>([null, null]);
  // A run that ended is kept, and compared with the one before it.
  // biome-ignore lint/correctness/useExhaustiveDependencies: setRuns writes a ref and a state setter
  const onEnd = useCallback((r: RunRecord) => {
    const prev = runsRef.current[runsRef.current.length - 1];
    setRuns([...runsRef.current, r]);
    setPick([prev?.id ?? null, r.id]);
  }, []);
  const { run, start, stop, running } = useRun(onEnd);
  const [selected, setSelected] = useState<string | null>(null);
  const [adding, setAdding] = useState<string | null>(null);
  const [lastKind, setLastKind] = useState('node');
  const [side, setSide] = useState<SideTab>('node');
  const [lower, setLower] = useState<LowerTab>('results');
  const [error, setError] = useState<string | null>(null);

  const stale = run !== null && run.text !== s.text;
  const live = run && !stale ? run.live : null;
  const lastReport =
    run && !stale ? run.outcome.reports[run.outcome.reports.length - 1] : undefined;
  const ks = useMemo(() => kinds(s.sc), [s.sc]);
  const defs = useMemo(() => nodes(s.sc), [s.sc]);
  const hasSink = defs.some((n) => n.sink);

  const mapNodes: MapNode[] = useMemo(() => {
    if (!live) return defs;
    const later = new Set(defs.filter((d) => d.later).map((d) => d.name));
    return [...live.nodes.values()].map((n) => ({ ...n, later: later.has(n.name), run: n }));
  }, [live, defs]);

  const choices: AddChoice[] = [
    ...(hasSink ? [] : [{ id: 'sink', label: 'gateway' }]),
    ...ks.map((k) => ({ id: k.name, label: kindLabel(k) })),
  ];

  const doRun = () => {
    if (running) return;
    start(s.text, s.name);
    if (lower === 'runs') setLower('results');
  };
  usePageKeys({ run: doRun, stop, undo: s.undo, redo: s.redo });
  const dropping = useDropFile((f) => {
    readScenario(f)
      .then((t) => s.load(t, nameOf(f.name)))
      .catch((e: unknown) => setError(e instanceof Error ? e.message : String(e)));
  });

  const select = (name: string | null) => {
    setSelected(name);
    if (name !== null) setSide('node');
  };
  const add = (x: number, y: number) => {
    const kind = adding ?? 'node';
    const name = freeName(s.sc, kind);
    s.edit((sc) => addNode(sc, x, y, kind).sc);
    select(name);
    if (kind === 'sink') setAdding(lastKind === 'sink' ? 'node' : lastKind);
  };
  const setAdd = (k: string | null) => {
    setAdding(k);
    if (k !== null && k !== 'sink') setLastKind(k);
  };

  const lowerTabs = [
    { id: 'results' as const, label: 'Results' },
    { id: 'text' as const, label: 'Text' },
    { id: 'runs' as const, label: `Runs${runs.length ? ` (${runs.length})` : ''}` },
  ];

  return (
    <div className="app">
      <Header s={s} onError={setError} />
      {error ? (
        <div className="banner bad" role="alert">
          <span>{error}</span>
          <button type="button" onClick={() => setError(null)}>
            Close
          </button>
        </div>
      ) : null}
      <main className="work">
        <section className="map-col card" aria-label="The map">
          <MapBar
            choices={choices}
            adding={adding}
            lastKind={hasSink && lastKind === 'sink' ? 'node' : lastKind}
            setAdding={setAdd}
            note={stale && run ? 'Edited since the last run: run it again to see the links.' : null}
          />
          <MapView
            nodes={mapNodes}
            selected={selected}
            adding={adding}
            fitKey={String(s.serial)}
            onSelect={select}
            onAdd={add}
            onMove={(n, x, y) => s.edit((sc) => moveNode(sc, n, x, y))}
            onRemove={(n) => {
              s.edit((sc) => removeNode(sc, n));
              setSelected(null);
            }}
            onStopAdding={() => setAdding(null)}
          />
          <Legend run={live !== null} />
        </section>
        <SidePanel
          s={s}
          tab={side}
          setTab={setSide}
          selected={selected}
          onSelect={select}
          live={live}
          result={lastReport?.nodes.find((n) => n.name === selected)}
          channels={(lastReport?.channels ?? []).map((c) => c.ch)}
        />
      </main>
      <RunBar
        run={run}
        stale={stale}
        onRun={doRun}
        onStop={stop}
        onShowErrors={() => setLower('text')}
      />
      <section className="lower card" aria-label="Results, text and runs">
        <Tabs
          label="Results, text and runs"
          tabs={lowerTabs}
          value={lower}
          onChange={setLower}
          idPrefix="lower"
        />
        <div
          role="tabpanel"
          id="lower-panel"
          aria-labelledby={`lower-tab-${lower}`}
          className="lower-panel"
        >
          {lower === 'results' ? (
            <ResultsView
              run={run}
              stale={stale}
              battery={run ? battery(read(run.text)) > 0 : false}
            />
          ) : null}
          {lower === 'text' ? (
            <TextView
              text={s.text}
              name={s.name}
              onChange={s.setText}
              errs={run?.outcome.errs ?? []}
              stale={stale}
            />
          ) : null}
          {lower === 'runs' ? (
            <RunsView
              runs={runs}
              pick={pick}
              setPick={setPick}
              onOpen={(r) => {
                if (s.dirty && !window.confirm('Open this run’s text in place of your changes?'))
                  return;
                s.load(r.text, r.name);
              }}
              onForget={(r) => setRuns(runsRef.current.filter((x) => x.id !== r.id))}
            />
          ) : null}
        </div>
      </section>
      <footer className="foot">
        The stack’s own code on a simulated radio, compiled to WebAssembly: it runs in your browser,
        nothing is sent anywhere. A model, not a measurement: it shows how the network behaves, not
        the range in your building.
      </footer>
      {dropping ? <div className="drop-overlay">Drop a .sim file to open it</div> : null}
    </div>
  );
}

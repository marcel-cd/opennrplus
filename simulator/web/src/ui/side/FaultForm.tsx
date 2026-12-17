// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A fault or a step at a time of the run: a node switched off or on,
// moved, put to sleep; a channel jammed or freed; the measurement's start,
// its results. The run it falls into is split there.

import { useId, useState } from 'react';
import { addAt } from '../../scenario/edit-steps';
import type { Cmd } from '../../scenario/lines';
import type { NodeDef } from '../../scenario/query';
import { Field, NumberInput } from '../controls';
import type { ScenarioState } from '../useScenario';

type What =
  'off' | 'on' | 'move' | 'sleep' | 'wake' | 'jam' | 'unjam' | 'mark' | 'report' | 'state';

const WHATS: readonly { id: What; label: string; node: boolean }[] = [
  { id: 'off', label: 'Switch a node off', node: true },
  { id: 'on', label: 'Switch a node on', node: true },
  { id: 'move', label: 'Move a node', node: true },
  { id: 'sleep', label: 'Put a node to sleep', node: true },
  { id: 'wake', label: 'Wake a node for good', node: true },
  { id: 'jam', label: 'Jam a channel', node: false },
  { id: 'unjam', label: 'Free every channel', node: false },
  { id: 'mark', label: 'Start the measurement', node: false },
  { id: 'report', label: 'Results of the measurement', node: false },
  { id: 'state', label: 'The state of every node', node: false },
];

interface Props {
  s: ScenarioState;
  nodes: NodeDef[];
  at: number; // ms, the time offered first
  channels: number[]; // those the last run used
}

export function FaultForm({ s, nodes, at, channels }: Props) {
  const ns = nodes.filter((n) => !n.sink);
  const [what, setWhat] = useState<What>('off');
  const [node, setNode] = useState(ns[0]?.name ?? '');
  const [t, setT] = useState(Math.round(at / 1000));
  const [xy, setXy] = useState<[number, number]>([0, 0]);
  const [jam, setJam] = useState<[number, number]>([channels[0] ?? 1657, -60]);
  const chList = useId();
  const w = WHATS.find((x) => x.id === what)!;
  const name = ns.some((n) => n.name === node) ? node : (ns[0]?.name ?? '');

  const cmd = (): Cmd | null => {
    if (w.node && name === '') return null;
    switch (what) {
      case 'off':
      case 'on':
        return { k: what, name };
      case 'move':
        return { k: 'move', name, x: String(xy[0]), y: String(xy[1]) };
      case 'sleep':
      case 'wake':
        return { k: 'sleepy', name, on: what === 'sleep' ? 'on' : 'off' };
      case 'jam':
        return { k: 'jam', ch: String(jam[0]), dbm: String(jam[1]) };
      default:
        return { k: what };
    }
  };
  const add = () => {
    const c = cmd();
    if (c) s.edit((sc) => addAt(sc, t * 1000, c));
  };

  return (
    <form
      className="fault-form"
      onSubmit={(e) => {
        e.preventDefault();
        add();
      }}
    >
      <Field label="What">
        {(id) => (
          <select id={id} value={what} onChange={(e) => setWhat(e.target.value as What)}>
            {WHATS.map((x) => (
              <option key={x.id} value={x.id}>
                {x.label}
              </option>
            ))}
          </select>
        )}
      </Field>
      {w.node ? (
        <Field label="Node">
          {(id) => (
            <select id={id} value={name} onChange={(e) => setNode(e.target.value)}>
              {ns.map((n) => (
                <option key={n.name} value={n.name}>
                  {n.name}
                </option>
              ))}
            </select>
          )}
        </Field>
      ) : null}
      {what === 'move' ? (
        <div className="row2">
          <Field label="to x (m)">
            {(id) => (
              <NumberInput id={id} value={xy[0]} step={1} onCommit={(v) => setXy([v, xy[1]])} />
            )}
          </Field>
          <Field label="y (m)">
            {(id) => (
              <NumberInput id={id} value={xy[1]} step={1} onCommit={(v) => setXy([xy[0], v])} />
            )}
          </Field>
        </div>
      ) : null}
      {what === 'jam' ? (
        <div className="row2">
          <datalist id={chList}>
            {channels.map((c) => (
              <option key={c} value={c} />
            ))}
          </datalist>
          <Field label="Channel">
            {(id) => (
              <input
                id={id}
                type="number"
                list={chList}
                value={jam[0]}
                onChange={(e) => setJam([Number(e.target.value), jam[1]])}
              />
            )}
          </Field>
          <Field label="at every node (dBm)">
            {(id) => (
              <NumberInput
                id={id}
                value={jam[1]}
                step={1}
                onCommit={(v) => setJam([jam[0], Math.round(v)])}
              />
            )}
          </Field>
        </div>
      ) : null}
      <Field label="At (s after the start)">
        {(id) => (
          <NumberInput id={id} value={t} min={0} step={10} onCommit={(v) => setT(Math.round(v))} />
        )}
      </Field>
      <button type="submit" disabled={cmd() === null}>
        Add at {t} s
      </button>
    </form>
  );
}

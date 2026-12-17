// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The world (its `world` line): where it is — open ground, a building with
// walls, or the path-loss exponent itself — the fading, the seed.

import { resetToWorld, setWorld } from '../../scenario/edit-setup';
import { world } from '../../scenario/query';
import { Field, NumberInput } from '../controls';
import type { ScenarioState } from '../useScenario';

const PLACES = [
  { exp: 30, label: 'Open ground: a link carries about 250 m' },
  { exp: 45, label: 'A building with walls: a link carries about 40 m' },
];

export function WorldPanel({ s }: { s: ScenarioState }) {
  const w = world(s.sc);
  const place = PLACES.some((p) => p.exp === w.exp) ? String(w.exp) : 'other';
  const put = (seed: number, fading: number, exp: number) =>
    s.edit((sc) => setWorld(sc, seed, fading, exp));
  return (
    <div className="panel-body">
      {w.i < 0 ? (
        <p className="hint">
          No <code>world</code> line: the engine’s world (seed 1, no fading, open ground). A change
          here writes one.
        </p>
      ) : null}
      {w.k === 'reset' ? (
        <div className="note">
          <p>
            This scenario begins with <code>reset</code>: it starts everything anew and forgets the
            settings file run before it. With <code>world</code> the settings file counts.
          </p>
          <button type="button" onClick={() => s.edit(resetToWorld)}>
            Use world in place of reset
          </button>
        </div>
      ) : null}
      <Field label="Where">
        {(id) => (
          <select
            id={id}
            value={place}
            onChange={(e) => {
              const v = e.target.value;
              put(w.seed, w.fading, v === 'other' ? (w.exp === 30 ? 35 : w.exp) : Number(v));
            }}
          >
            {PLACES.map((p) => (
              <option key={p.exp} value={String(p.exp)}>
                {p.label}
              </option>
            ))}
            <option value="other">Another path-loss exponent</option>
          </select>
        )}
      </Field>
      {place === 'other' ? (
        <Field
          label="Path-loss exponent, times ten"
          hint="20 to 60: how fast the signal falls with distance"
        >
          {(id) => (
            <NumberInput
              id={id}
              value={w.exp}
              min={20}
              max={60}
              step={1}
              onCommit={(v) => put(w.seed, w.fading, Math.round(v))}
            />
          )}
        </Field>
      ) : null}
      <Field
        label="Fading (dB)"
        hint="Each reception up or down by up to this much, at random; 0: none"
      >
        {(id) => (
          <NumberInput
            id={id}
            value={w.fading}
            min={0}
            max={30}
            step={1}
            onCommit={(v) => put(w.seed, Math.round(v), w.exp)}
          />
        )}
      </Field>
      <Field label="Seed" hint="The same seed, the same run; another seed, another draw of chance">
        {(id) => (
          <NumberInput
            id={id}
            value={w.seed}
            min={0}
            step={1}
            onCommit={(v) => put(Math.round(v), w.fading, w.exp)}
          />
        )}
      </Field>
    </div>
  );
}

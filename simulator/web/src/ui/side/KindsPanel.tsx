// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The kinds of nodes (`kind` lines): per kind its link (listening, a slot
// only, sleeping), its report (octets, every, confirmed) and a message
// from the backend (every, octets). The engine's `node` and `sleepy` are
// built in.

import { useId, useState } from 'react';
import { addKind, removeKind, setKind } from '../../scenario/edit-setup';
import { validName } from '../../scenario/lines';
import { type Kind, kinds, type Link, nodes } from '../../scenario/query';
import { Field, NumberInput } from '../controls';
import { plural } from '../format';
import type { ScenarioState } from '../useScenario';
import { LINK_WORDS } from '../words';

const SDU_MAX = 1500; // octets of one message (ONRP_NET_SDU_MAX)

function KindForm({ k, used, s }: { k: Kind; used: number; s: ScenarioState }) {
  const put = (c: Partial<Kind>) => s.edit((sc) => setKind(sc, { ...k, ...c }));
  const confirmed = useId();
  return (
    <fieldset className="kind">
      <legend>
        {k.name} <span className="hint">· {plural(used, 'node')}</span>
      </legend>
      <Field label="Link">
        {(id) => (
          <select id={id} value={k.link} onChange={(e) => put({ link: e.target.value as Link })}>
            {(Object.keys(LINK_WORDS) as Link[]).map((l) => (
              <option key={l} value={l}>
                {LINK_WORDS[l]}
              </option>
            ))}
          </select>
        )}
      </Field>
      <div className="row2">
        <Field label="Report (octets)">
          {(id) => (
            <NumberInput
              id={id}
              value={k.size}
              min={1}
              max={SDU_MAX}
              step={1}
              onCommit={(v) => put({ size: Math.round(v) })}
            />
          )}
        </Field>
        <Field label="every (s)">
          {(id) => (
            <NumberInput
              id={id}
              value={k.every}
              min={1}
              step={1}
              onCommit={(v) => put({ every: Math.round(v) })}
            />
          )}
        </Field>
      </div>
      <div className="check">
        <input
          id={confirmed}
          type="checkbox"
          checked={k.qos}
          onChange={(e) => put({ qos: e.target.checked })}
        />
        <label htmlFor={confirmed}>Confirmed by the gateway (QoS 1)</label>
      </div>
      <div className="row2">
        <Field label="From the backend every (s, 0: none)">
          {(id) => (
            <NumberInput
              id={id}
              value={k.down}
              min={0}
              step={1}
              onCommit={(v) => put({ down: Math.round(v) })}
            />
          )}
        </Field>
        <Field label="its octets">
          {(id) => (
            <NumberInput
              id={id}
              value={k.downSize}
              min={1}
              max={SDU_MAX}
              step={1}
              disabled={k.down === 0}
              onCommit={(v) => put({ downSize: Math.round(v) })}
            />
          )}
        </Field>
      </div>
      <button
        type="button"
        className="danger small"
        disabled={used > 0}
        title={used > 0 ? 'Nodes are of this kind' : undefined}
        onClick={() => s.edit((sc) => removeKind(sc, k.name))}
      >
        Remove the kind {k.name}
      </button>
    </fieldset>
  );
}

export function KindsPanel({ s }: { s: ScenarioState }) {
  const ks = kinds(s.sc);
  const ns = nodes(s.sc);
  const [name, setName] = useState('');
  const nameId = useId();
  const count = (k: string) => ns.filter((n) => n.kind === k).length;
  const free =
    validName(name) && name !== 'sink' && name !== 'app' && !ks.some((k) => k.name === name);
  const own = ks.filter((k) => !k.builtin);
  return (
    <div className="panel-body">
      <p className="hint">
        Built in: <b>node</b> (listens always, may route) and <b>sleepy</b>; both report 12 octets
        every 10 s. Up to {8 - 2} kinds of your own.
      </p>
      {own.map((k) => (
        <KindForm key={k.name} k={k} used={count(k.name)} s={s} />
      ))}
      <form
        className="add-row"
        onSubmit={(e) => {
          e.preventDefault();
          if (!free) return;
          s.edit((sc) => addKind(sc, name));
          setName('');
        }}
      >
        <label htmlFor={nameId}>A new kind</label>
        <input
          id={nameId}
          type="text"
          value={name}
          placeholder="sensor"
          spellCheck={false}
          onChange={(e) => setName(e.target.value)}
          aria-invalid={name !== '' && !free}
        />
        <button type="submit" disabled={!free || own.length >= 6}>
          Add
        </button>
      </form>
    </div>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The nodes: all of them to pick from, or the selected one to edit — its
// name, its kind (or the gateway's radio), its place — with what the last
// run said of it.

import type { NodeResult } from '../../run/events';
import { marginDb } from '../../run/events';
import type { Live } from '../../run/live';
import { moveNode, removeNode, renameNode, setNodeKind } from '../../scenario/edit-nodes';
import { validName } from '../../scenario/lines';
import { kinds, nodes } from '../../scenario/query';
import { Field, NumberInput, TextInput } from '../controls';
import { fmtLat, fmtUa } from '../format';
import type { ScenarioState } from '../useScenario';
import { kindLabel, nodeKindLabel } from '../words';

interface Props {
  s: ScenarioState;
  selected: string | null;
  onSelect: (name: string | null) => void;
  live: Live | null;
  result: NodeResult | undefined;
}

const MAX = 64; // nodes the engine holds (ONRP_SIM_MAX_NODES)

export function NodePanel({ s, selected, onSelect, live, result }: Props) {
  const ns = nodes(s.sc);
  const ks = kinds(s.sc);
  const n = ns.find((x) => x.name === selected);
  if (!n) {
    return (
      <div className="panel-body">
        <p className="hint">
          {ns.length} of at most {MAX} nodes. Pick one here or on the map; click the map with “Add a
          node” to place a new one.
        </p>
        <ul className="node-list">
          {ns.map((x) => (
            <li key={x.name}>
              <button type="button" onClick={() => onSelect(x.name)}>
                <span className="nm">{x.name}</span>
                <span className="hint">{nodeKindLabel(x.kind, ks)}</span>
                <span className="hint num">
                  {x.x}, {x.y} m
                </span>
              </button>
            </li>
          ))}
        </ul>
      </div>
    );
  }
  const otherSink = ns.some((x) => x.sink && x.name !== n.name);
  const taken = new Set(ns.map((x) => x.name));
  const ln = live?.nodes.get(n.name);
  return (
    <div className="panel-body">
      <div className="panel-head">
        <h2>{n.name}</h2>
        <button type="button" className="link-btn" onClick={() => onSelect(null)}>
          All nodes
        </button>
      </div>
      <Field label="Name" hint="Up to 11 letters or digits">
        {(id) => (
          <TextInput
            id={id}
            value={n.name}
            valid={(v) => validName(v) && !taken.has(v)}
            onCommit={(v) => {
              s.edit((sc) => renameNode(sc, n.name, v));
              onSelect(v);
            }}
          />
        )}
      </Field>
      <Field label="Kind">
        {(id) => (
          <select
            id={id}
            value={n.kind}
            onChange={(e) => s.edit((sc) => setNodeKind(sc, n.name, e.target.value))}
          >
            <option value="sink" disabled={otherSink}>
              gateway{otherSink ? ' (there is one)' : ''}
            </option>
            {ks.map((k) => (
              <option key={k.name} value={k.name}>
                {kindLabel(k)}
              </option>
            ))}
            {n.kind === 'app' || (!n.sink && !ks.some((k) => k.name === n.kind)) ? (
              <option value={n.kind}>{nodeKindLabel(n.kind, ks)}</option>
            ) : null}
          </select>
        )}
      </Field>
      <div className="row2">
        <Field label="x (m)">
          {(id) => (
            <NumberInput
              id={id}
              value={n.x}
              step={1}
              onCommit={(v) => s.edit((sc) => moveNode(sc, n.name, v, n.y))}
            />
          )}
        </Field>
        <Field label="y (m)">
          {(id) => (
            <NumberInput
              id={id}
              value={n.y}
              step={1}
              onCommit={(v) => s.edit((sc) => moveNode(sc, n.name, n.x, v))}
            />
          )}
        </Field>
      </div>
      {n.later ? (
        <p className="hint">Added while the network runs (its line comes after a run).</p>
      ) : null}
      {ln && !n.sink ? (
        <p className="node-now">
          {!ln.on
            ? 'Switched off at the end of the run.'
            : !ln.linked
              ? 'Without a link at the end of the run.'
              : `Its parent ${ln.parent}, ${ln.rssi} dBm: ${marginDb(ln.rssi)} dB above the noise.${ln.router ? ' It routes.' : ''}`}
        </p>
      ) : null}
      {result ? (
        <dl className="facts">
          <dt>Hops</dt>
          <dd>{result.hops < 0 ? 'no way' : result.hops}</dd>
          <dt>Reports</dt>
          <dd>
            {result.got} of {result.sent} delivered, {result.lost} lost
          </dd>
          <dt>Latency</dt>
          <dd>
            {fmtLat(result.lat_p50)} half, {fmtLat(result.lat_p95)} 95 %
          </dd>
          <dt>Current</dt>
          <dd>
            {fmtUa(result.ua_off)} radio off between, {fmtUa(result.ua_on)} left on
          </dd>
        </dl>
      ) : null}
      <button
        type="button"
        className="danger"
        onClick={() => {
          s.edit((sc) => removeNode(sc, n.name));
          onSelect(null);
        }}
      >
        Remove {n.name}
      </button>
    </div>
  );
}

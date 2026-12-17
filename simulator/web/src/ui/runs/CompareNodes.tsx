// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The nodes of two reports side by side: per node its value in the first
// and, where it differs, in the second, the better one marked.

import { useId, useState } from 'react';
import { NODE_FIELDS, nodePairs, type Row } from '../../run/compare';
import type { NodeResult } from '../../run/events';

function cell(r: Row<NodeResult>) {
  const show = (v: unknown) => (v === undefined ? '—' : v === '' ? 'none' : String(v));
  if (!r.diff) return <td className="num">{show(r.a)}</td>;
  return (
    <td className="num changed">
      <span className={r.winner === 'a' ? 'better' : r.winner === 'b' ? 'worse' : undefined}>
        {show(r.a)}
      </span>
      {' → '}
      <span className={r.winner === 'b' ? 'better' : r.winner === 'a' ? 'worse' : undefined}>
        {show(r.b)}
      </span>
    </td>
  );
}

export function CompareNodes({ a, b }: { a: NodeResult[]; b: NodeResult[] }) {
  const [all, setAll] = useState(false);
  const allId = useId();
  const pairs = nodePairs(a, b);
  const shown = all ? pairs : pairs.filter((p) => p.diff);
  return (
    <section className="block">
      <div className="block-head">
        <h3>Each node: first run → second run</h3>
        <span className="check">
          <input
            id={allId}
            type="checkbox"
            checked={all}
            onChange={(e) => setAll(e.target.checked)}
          />
          <label htmlFor={allId}>Also the nodes that are the same</label>
        </span>
      </div>
      {shown.length === 0 ? (
        <p className="hint">Every node the same.</p>
      ) : (
        <div className="table-wrap">
          <table className="sort-table">
            <thead>
              <tr>
                <th scope="col">Node</th>
                {NODE_FIELDS.map((f) => (
                  <th key={f.key} scope="col" className="num">
                    {f.label}
                  </th>
                ))}
              </tr>
            </thead>
            <tbody>
              {shown.map((p) => (
                <tr key={p.name}>
                  <th scope="row">
                    {p.name}
                    {!p.a ? (
                      <span className="hint"> (second only)</span>
                    ) : !p.b ? (
                      <span className="hint"> (first only)</span>
                    ) : null}
                  </th>
                  {p.rows.map((r) => (
                    <Cell key={r.field.key} r={r} />
                  ))}
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}
    </section>
  );
}

const Cell = ({ r }: { r: Row<NodeResult> }) => cell(r);

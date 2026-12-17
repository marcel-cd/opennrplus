// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A table sorted by the column whose heading was clicked (again: the other
// way round).

import { type ReactNode, useState } from 'react';

export interface Col<T> {
  key: string;
  label: ReactNode;
  title?: string;
  value: (r: T) => number | string;
  cell?: (r: T) => ReactNode;
  num?: boolean;
}

interface Props<T> {
  caption: string;
  cols: Col<T>[];
  rows: T[];
  rowKey: (r: T) => string;
  rowClass?: (r: T) => string | undefined;
}

export function SortTable<T>({ caption, cols, rows, rowKey, rowClass }: Props<T>) {
  const [by, setBy] = useState<{ key: string; up: boolean } | null>(null);
  const col = cols.find((c) => c.key === by?.key);
  const sorted = col
    ? rows.slice().sort((a, b) => {
        const x = col.value(a);
        const y = col.value(b);
        const d =
          typeof x === 'number' && typeof y === 'number'
            ? x - y
            : String(x).localeCompare(String(y), undefined, { numeric: true });
        return by?.up ? d : -d;
      })
    : rows;
  const sortBy = (key: string) =>
    setBy((b) => (b?.key === key ? { key, up: !b.up } : { key, up: true }));
  return (
    <div className="table-wrap">
      <table className="sort-table">
        <caption className="sr-only">{caption}</caption>
        <thead>
          <tr>
            {cols.map((c) => (
              <th
                key={c.key}
                scope="col"
                className={c.num ? 'num' : undefined}
                aria-sort={by?.key === c.key ? (by.up ? 'ascending' : 'descending') : undefined}
              >
                <button type="button" title={c.title} onClick={() => sortBy(c.key)}>
                  {c.label}
                  <span className="sort" aria-hidden="true">
                    {by?.key === c.key ? (by.up ? '▲' : '▼') : ''}
                  </span>
                </button>
              </th>
            ))}
          </tr>
        </thead>
        <tbody>
          {sorted.map((r) => (
            <tr key={rowKey(r)} className={rowClass?.(r)}>
              {cols.map((c) => (
                <td key={c.key} className={c.num ? 'num' : undefined}>
                  {c.cell ? c.cell(r) : c.value(r)}
                </td>
              ))}
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

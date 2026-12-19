// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The messages of `send` and of the apps: who got which from whom, over how
// many hops and how long it was on its way; and what each sender was told.

import type { MsgRow } from '../../run/results';
import { fmtClock } from '../../scenario/steps';
import { type Col, SortTable } from './SortTable';

const t = (r: MsgRow) => (r.k === 'got' ? r.m.t : r.t);

const COLS: Col<MsgRow>[] = [
  { key: 't', label: 'Time', num: true, value: t, cell: (r) => fmtClock(t(r)) },
  { key: 'node', label: 'Node', value: (r) => (r.k === 'got' ? r.m.node : r.node) },
  {
    key: 'what',
    label: 'What',
    value: (r) =>
      r.k === 'told'
        ? r.ok
          ? 'told: delivered'
          : 'told: not delivered'
        : `got ${r.m.len} bytes from ${r.m.from}${r.m.all ? ', sent to all' : ''}${r.m.qos === 1 ? ', confirmed' : ''}`,
  },
  { key: 'hops', label: 'Hops', num: true, value: (r) => (r.k === 'got' ? r.m.hops : '') },
  {
    key: 'delay',
    label: 'On its way',
    num: true,
    value: (r) => (r.k === 'got' && r.m.delay_ms >= 0 ? r.m.delay_ms : -1),
    cell: (r) => (r.k === 'got' && r.m.delay_ms >= 0 ? `${r.m.delay_ms} ms` : ''),
  },
];

export function MsgTable({ rows }: { rows: MsgRow[] }) {
  return (
    <section className="block">
      <h3>Messages</h3>
      <SortTable
        caption="The messages of send and of the apps"
        cols={COLS}
        rows={rows}
        rowKey={(r) => `${r.k}-${t(r)}-${r.k === 'got' ? r.m.node : r.node}`}
        rowClass={(r) => (r.k === 'told' && !r.ok ? 'bad' : undefined)}
      />
    </section>
  );
}

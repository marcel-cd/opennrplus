// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The network as `state` wrote it: one line per node.

import { marginClass, marginDb, type NodeState } from '../../run/events';
import { type Col, SortTable } from './SortTable';

const COLS: Col<NodeState>[] = [
  { key: 'name', label: 'Node', value: (r) => r.name },
  {
    key: 'what',
    label: 'Is',
    value: (r) =>
      r.sink
        ? 'gateway'
        : !r.on
          ? 'off'
          : !r.linked
            ? 'without a link'
            : r.router
              ? 'routes'
              : 'linked',
  },
  { key: 'parent', label: 'Parent', value: (r) => r.parent },
  {
    key: 'margin',
    label: 'Margin',
    num: true,
    value: (r) => (r.parent ? marginDb(r.rssi) : -999),
    cell: (r) =>
      r.parent ? <span className={`mg m-${marginClass(r.rssi)}`}>{marginDb(r.rssi)} dB</span> : '',
  },
  { key: 'ch', label: 'Channel', num: true, value: (r) => r.ch },
  { key: 'mcs', label: 'MCS', num: true, value: (r) => r.mcs },
  { key: 'children', label: 'Children', num: true, value: (r) => r.children },
  { key: 'sent', label: 'Sent', num: true, value: (r) => r.sent },
  { key: 'got', label: 'Got', num: true, value: (r) => r.got },
  { key: 'lost', label: 'Lost', num: true, value: (r) => r.lost },
  { key: 'fwd', label: 'Passed on', num: true, value: (r) => r.fwd },
];

export function StateTable({ nodes }: { nodes: NodeState[] }) {
  return (
    <SortTable
      caption="Each node as it stood"
      cols={COLS}
      rows={nodes}
      rowKey={(r) => r.name}
      rowClass={(r) => (!r.on ? 'off' : !r.sink && !r.linked ? 'bad' : undefined)}
    />
  );
}

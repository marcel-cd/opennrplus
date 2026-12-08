// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import type { ReactNode } from 'react';
import { Card, Empty } from '../../components/ui/Page.js';
import { useChangeDiagnostics } from '../../hooks/api/diagnostics.js';
import { type NodeModel, useNetworkModel } from '../../hooks/useNetworkModel.js';
import { num, type Section, sec } from '../../lib/diag.js';

interface Row {
  key: string;
  who: ReactNode;
  s: (name: string) => Section | undefined;
}

function Table({
  title,
  hint,
  rows,
  cols,
}: {
  title: string;
  hint: string;
  rows: Row[];
  cols: [string, string, string][];
}) {
  return (
    <Card flush title={title} hint={hint}>
      <div className="table-wrap">
        <table className="t">
          <thead>
            <tr>
              <th />
              {cols.map(([label]) => (
                <th key={label} className="num">
                  {label}
                </th>
              ))}
            </tr>
          </thead>
          <tbody>
            {rows.map((r) => (
              <tr key={r.key}>
                <td style={{ fontWeight: 600 }}>{r.who}</td>
                {cols.map(([label, section, field]) => (
                  <td key={label} className="num">
                    {num(r.s(section), field) ?? '—'}
                  </td>
                ))}
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </Card>
  );
}

const nodeRow = (n: NodeModel): Row => ({
  key: n.device.id,
  who: (
    <Link to="/nodes/$nodeId" params={{ nodeId: n.device.id }}>
      {n.name}
    </Link>
  ),
  s: (name) => sec(n.live, name),
});

/** Every message and every radio block, live (plan 6.3e, 6.3b). */
export function TrafficTab() {
  const { on, nodes, gateways } = useNetworkModel();
  const change = useChangeDiagnostics();
  if (!on) {
    return (
      <Card>
        <Empty title="Traffic shows while diagnostics are on">
          <p className="hint" style={{ fontSize: 14 }}>
            Turned on, every gateway and node reports its counters every round: messages, radio
            blocks, acknowledgements, resends, losses. You see them live; nothing is stored.
          </p>
          <button
            type="button"
            className="btn primary"
            disabled={change.isPending}
            onClick={() => change.mutate({ on: true })}
          >
            Turn diagnostics on
          </button>
          <span className="hint">
            Costs airtime and battery while on: about 2 radio blocks per node and round.
          </span>
        </Empty>
      </Card>
    );
  }
  const rows: Row[] = [
    ...gateways.map((g) => ({
      key: g.gateway.id,
      who: (
        <Link to="/gateways/$gatewayId" params={{ gatewayId: g.gateway.id }}>
          {g.gateway.name ?? g.gateway.code} <span className="hint">to the nodes</span>
        </Link>
      ),
      s: (name: string) => sec(g.radio, name),
    })),
    ...nodes.map(nodeRow),
  ];
  return (
    <>
      <Table
        title="Messages"
        hint="What the apps send and get, after DLC and CVG put the radio blocks together (TS 103 636-5)."
        rows={rows}
        cols={[
          ['Sent', 'net', 'out'],
          ['Parts sent', 'net', 'pduOut'],
          ['Received', 'net', 'in'],
          ['From parts', 'net', 'segIn'],
          ['Sent again', 'net', 'retx'],
          ['Lost', 'net', 'lost'],
          ['Dropped', 'net', 'discarded'],
          ['Duplicates', 'net', 'dup'],
        ]}
      />
      <Table
        title="Radio blocks"
        hint="Each transport block and its HARQ acknowledgement (TS 103 636-4 5.5)."
        rows={rows}
        cols={[
          ['Sent', 'data', 'tbs'],
          ['ACK', 'data', 'acked'],
          ['NACK', 'data', 'nacked'],
          ['Sent again', 'data', 'retx'],
          ['Given up', 'data', 'failed'],
          ['Received', 'data', 'rx'],
          ['Answers missed', 'data', 'miss'],
          ['Keep-alives', 'data', 'keepalive'],
          ['By random access', 'data', 'raTx'],
        ]}
      />
      <Table
        title="Connection"
        hint="How the nodes keep in touch with their gateway (TS 103 636-4 5.1, 5.3, 5.8)."
        rows={nodes.map(nodeRow)}
        cols={[
          ['Beacons heard', 'macStats', 'beacons'],
          ['Missed', 'macStats', 'missed'],
          ['Syncs', 'macStats', 'syncs'],
          ['Link lost', 'macStats', 'lost'],
          ['Random access', 'macStats', 'raTx'],
          ['Unanswered', 'macStats', 'raNoresp'],
          ['Answers late', 'macStats', 'respLate'],
          ['Answers not waited for', 'macStats', 'respState'],
          ['Answers from another FT', 'macStats', 'respSender'],
          ['Associations', 'macStats', 'assocOk'],
          ['Refused', 'macStats', 'assocRej'],
        ]}
      />
      <Card title="Why a message gets lost">
        <ul
          style={{ margin: 0, paddingLeft: 20, display: 'flex', flexDirection: 'column', gap: 6 }}
        >
          <li>
            <b>The link broke</b> — the gateway restarted or the node moved out of range; the node
            searches again and re-associates.
          </li>
          <li>
            <b>HARQ gave up</b> — a block was not acknowledged after{' '}
            <span className="mono">harq.max_retx</span> tries.
          </li>
          <li>
            <b>It waited too long</b> — a part of a long message did not come within the reassembly
            time.
          </li>
          <li>
            <b>No room</b> — the node's send buffers were full.
          </li>
        </ul>
        <span className="hint">
          Counted since each device started. Bytes and airtime used are not counted by the stack
          yet.
        </span>
      </Card>
    </>
  );
}

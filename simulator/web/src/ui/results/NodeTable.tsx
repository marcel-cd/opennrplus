// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Each node of a report (its `result` event): hops, parent, margin, its
// reports sent, delivered and lost, latency, link losses, radio time,
// current and the days a battery lasts.

import { marginClass, marginDb, NOISE_DBM, type NodeResult } from '../../run/events';
import { fmtLat, fmtRadio, fmtUa } from '../format';
import { type Col, SortTable } from './SortTable';

const kindWord = (k: string) => (k === 'sink' ? 'gateway' : k);

function cols(battery: boolean): Col<NodeResult>[] {
  const c: Col<NodeResult>[] = [
    { key: 'name', label: 'Node', value: (r) => r.name },
    { key: 'kind', label: 'Kind', value: (r) => kindWord(r.kind) },
    {
      key: 'hops',
      label: 'Hops',
      num: true,
      value: (r) => r.hops,
      cell: (r) => (r.hops < 0 ? 'none' : r.hops),
    },
    {
      key: 'parent',
      label: 'Parent',
      value: (r) => r.parent,
      cell: (r) => (r.router ? `${r.parent} · routes` : r.parent),
    },
    {
      key: 'margin',
      label: 'Margin',
      title: `The parent's signal above the noise (${NOISE_DBM} dBm)`,
      num: true,
      value: (r) => (r.parent ? marginDb(r.rssi) : -999),
      cell: (r) =>
        r.parent ? (
          <span className={`mg m-${marginClass(r.rssi)}`}>{marginDb(r.rssi)} dB</span>
        ) : (
          ''
        ),
    },
    { key: 'sent', label: 'Sent', num: true, value: (r) => r.sent },
    {
      key: 'got',
      label: 'Got',
      title: 'Reports that arrived at the gateway',
      num: true,
      value: (r) => r.got,
    },
    { key: 'lost', label: 'Lost', num: true, value: (r) => r.lost },
    {
      key: 'p50',
      label: 'Latency ½',
      title: 'Half of its reports arrived within',
      num: true,
      value: (r) => r.lat_p50,
      cell: (r) => (r.got ? fmtLat(r.lat_p50) : ''),
    },
    {
      key: 'p95',
      label: '95 %',
      title: '95 % of its reports arrived within',
      num: true,
      value: (r) => r.lat_p95,
      cell: (r) => (r.got ? fmtLat(r.lat_p95) : ''),
    },
    { key: 'losses', label: 'Link losses', num: true, value: (r) => r.link_losses },
    {
      key: 'radio',
      label: 'Radio on',
      title: 'Transmitting and receiving',
      num: true,
      value: (r) => r.tx_ms + r.rx_ms,
      cell: (r) => fmtRadio(r.tx_ms + r.rx_ms),
    },
    {
      key: 'ua',
      label: 'Current',
      title: 'Radio switched off between exchanges / left activated (an estimate)',
      num: true,
      value: (r) => r.ua_off,
      cell: (r) => `${fmtUa(r.ua_off)} / ${fmtUa(r.ua_on)}`,
    },
  ];
  if (battery) {
    c.push({
      key: 'days',
      label: 'Days',
      title: 'A battery lasts, radio off between / left on',
      num: true,
      value: (r) => r.days_off,
      cell: (r) => `${r.days_off} / ${r.days_on}`,
    });
  }
  return c;
}

export function NodeTable({ nodes, battery }: { nodes: NodeResult[]; battery: boolean }) {
  return (
    <SortTable
      caption="Each node"
      cols={cols(battery)}
      rows={nodes}
      rowKey={(r) => r.name}
      rowClass={(r) =>
        !r.on ? 'off' : r.kind !== 'sink' && (r.hops < 0 || r.lost > 0) ? 'bad' : undefined
      }
    />
  );
}

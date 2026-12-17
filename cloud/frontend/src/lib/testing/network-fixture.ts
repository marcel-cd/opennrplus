// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, DiagnosticsState, Gateway } from '@opennrplus/shared';
import type { NodeView } from '../nodes.js';

/**
 * A small network for the unit tests, as the dev bench runs it: one
 * gateway (sink 7, channel 1663), three nodes below it, one of them a
 * router (channel 1677) with a node of its own.
 */
export const GW = { id: 'gw1', code: 'GW-01', name: 'GW-Olimex' } as Gateway;
export const GW2 = { id: 'gw2', code: 'GW-02', name: null } as unknown as Gateway;

export function view(
  id: string,
  name: string,
  longRdId: number,
  gatewayId: string = GW.id,
): NodeView {
  return {
    device: { id, code: id, servedByGatewayId: gatewayId } as unknown as NodeView['device'],
    reg: { longRdId, admittedBy: null } as unknown as NodeView['reg'],
    name,
    model: 'nRF9151 DK',
    eui64: null,
  };
}

export const VIEWS: NodeView[] = [
  view('dk1', 'DK1', 258),
  view('th1', 'Thingy 1', 256),
  view('th2', 'Thingy 2', 257),
  view('dk2', 'DK2', 260),
];

const at = new Date('2026-12-08T09:00:00Z');

function live(
  source: DiagLive['source'],
  deviceId: string | null,
  sections: DiagLive['sections'],
  children: DiagLive['children'] = [],
  gatewayId: string = GW.id,
): DiagLive {
  return { source, gatewayId, deviceId, at, seq: 1, rounds: 1, approx: false, sections, children };
}

/** A node's round: its parent (ftLongId), what it hears of it. */
export function nodeRound(id: string, parent: number, rssi2: number, cell?: number) {
  return live('node', id, {
    mac: { ftLongId: parent, carrier: 1663 },
    sync: { rssi_2: rssi2, routeCost: parent === 7 ? 0 : 9 },
    ...(cell ? { cell: { carrier: cell, children: 1, longId: 257 } } : {}),
  });
}

export function radioRound(
  sink: number,
  children: DiagLive['children'],
  gatewayId: string = GW.id,
) {
  return live('radio', null, { mac: { longId: sink, carrier: 1663 } }, children, gatewayId);
}

export const DIAG: DiagnosticsState = {
  on: true,
  intervalS: 30,
  intervalSet: null,
  live: [
    radioRound(7, [
      { longId: 258, rssi_2: -73, snr: 96, profile: 'default', lastSeenMs: 900 },
      { longId: 256, rssi_2: -95, snr: 30, profile: 'battery', lastSeenMs: 1800 },
      { longId: 257, rssi_2: -64, snr: 97, profile: 'router', ftMode: true, lastSeenMs: 9300 },
    ]),
    nodeRound('dk1', 7, -75),
    nodeRound('th1', 7, -95),
    nodeRound('th2', 7, -64, 1677),
    nodeRound('dk2', 257, -70),
  ],
};

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The network as it stands during a run, for the map: the commands the
// run took (a node added, switched on or off, moved, put to sleep) and the
// events they led to (a link up or down, a parent, a router).

import { type Cmd, metres, parse } from '../scenario/lines';
import { read } from '../scenario/model';
import { type Kind, kinds as kindsOf } from '../scenario/query';
import type { Ev } from './events';

export interface LiveNode {
  name: string;
  x: number; // m
  y: number;
  sink: boolean;
  sleepy: boolean;
  mayRoute: boolean;
  on: boolean;
  linked: boolean;
  router: boolean;
  parent: string;
  rssi: number;
}

export interface Live {
  t: number; // ms simulated so far
  started: boolean;
  nodes: Map<string, LiveNode>;
}

export const emptyLive = (): Live => ({ t: 0, started: false, nodes: new Map() });

/** The kinds of a scenario, for the nodes it adds. */
export const liveKinds = (scenario: string): Kind[] => kindsOf(read(scenario));

/** A command the engine took (refused: not called). */
export function applyCmd(l: Live, text: string, ks: Kind[]): void {
  const c: Cmd = parse(text);
  const nd = 'name' in c ? l.nodes.get(c.name) : undefined;
  switch (c.k) {
    case 'reset':
      l.nodes.clear();
      l.started = false;
      break;
    case 'node': {
      const kind = c.kind ?? 'node';
      const k = ks.find((x) => x.name === kind);
      const sink = kind === 'sink';
      const sleepy = !sink && k?.link === 'sleep';
      l.nodes.set(c.name, {
        name: c.name,
        x: metres(c.x),
        y: metres(c.y),
        sink,
        sleepy,
        mayRoute: !sink && !sleepy && k?.link !== 'slot',
        on: l.started,
        linked: false,
        router: false,
        parent: '',
        rssi: 0,
      });
      break;
    }
    case 'start':
      l.started = true;
      for (const n of l.nodes.values()) n.on = true;
      break;
    case 'off':
      if (nd) Object.assign(nd, { on: false, linked: false, router: false, parent: '' });
      break;
    case 'on':
      if (nd) nd.on = true;
      break;
    case 'move':
      if (nd) Object.assign(nd, { x: metres(c.x), y: metres(c.y) });
      break;
    case 'sleepy':
      if (nd && !nd.sink) Object.assign(nd, { sleepy: c.on === 'on', linked: false, parent: '' });
      break;
    default:
      break;
  }
}

/** What the events say of the nodes. */
export function applyEvents(l: Live, evs: Ev[]): void {
  for (const e of evs) {
    if ('t' in e && typeof e.t === 'number') l.t = Math.max(l.t, e.t);
    if (e.ev === 'link' || e.ev === 'parent' || e.ev === 'role') {
      const nd = l.nodes.get(e.node);
      if (!nd) continue;
      if (e.ev === 'link') {
        nd.linked = e.up;
        if (!e.up) nd.parent = '';
      } else if (e.ev === 'parent') {
        nd.parent = e.parent;
        nd.rssi = e.rssi;
      } else {
        nd.router = e.router;
      }
    }
  }
}

/** A copy React can hold. */
export const snapshot = (l: Live): Live => ({
  t: l.t,
  started: l.started,
  nodes: new Map([...l.nodes].map(([k, v]) => [k, { ...v }])),
});

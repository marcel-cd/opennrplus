// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// What the editor shows of a scenario, read from its lines: the world, the
// kinds of nodes, the nodes, the settings on top of the settings file.
// Defaults and rules are the engine's (eng_cmd.c, eng_conf.c, eng_net.c).

import { type Attr, cnum, metres } from './lines';
import { find, type Scenario } from './model';

export type Link = 'listen' | 'slot' | 'sleep';

export interface Kind {
  name: string;
  link: Link;
  size: number; // octets of a report
  every: number; // s between reports
  qos: boolean; // confirmed
  down: number; // s between messages from the backend, 0: none
  downSize: number; // their octets
  builtin: boolean;
  i: number; // the line that defines it, -1: built in
}

const kindDefaults = { size: 12, every: 10, qos: false, down: 0, downSize: 12 };

/** The engine's two kinds: `node` listens always, `sleepy` sleeps. */
export const BUILTIN: readonly Kind[] = [
  { name: 'node', link: 'listen', ...kindDefaults, builtin: true, i: -1 },
  { name: 'sleepy', link: 'sleep', ...kindDefaults, builtin: true, i: -1 },
];

function applyAttrs(k: Kind, attrs: Attr[]): Kind {
  const r = { ...k };
  for (const [key, v] of attrs) {
    if (key === 'size') r.size = cnum(v);
    else if (key === 'every') r.every = cnum(v);
    else if (key === 'qos') r.qos = cnum(v) !== 0;
    else if (key === 'down') r.down = cnum(v);
    else if (key === 'down_size') r.downSize = cnum(v);
    else if (key === 'link' && (v === 'listen' || v === 'slot' || v === 'sleep')) r.link = v;
  }
  return r;
}

/** Every kind: the built-in ones, then those of `kind` lines in their order. */
export function kinds(sc: Scenario): Kind[] {
  const out = BUILTIN.map((k) => ({ ...k }));
  for (const { i, c } of find(sc, 'kind')) {
    const at = out.findIndex((k) => k.name === c.name);
    if (at >= 0) out[at] = applyAttrs(out[at]!, c.attrs);
    else
      out.push(
        applyAttrs({ name: c.name, link: 'listen', ...kindDefaults, builtin: false, i }, c.attrs),
      );
  }
  return out;
}

/** A kind's attributes as the page writes them. */
export function kindAttrs(k: Kind): Attr[] {
  const a: Attr[] = [
    ['link', k.link],
    ['size', String(k.size)],
    ['every', String(k.every)],
  ];
  if (k.qos) a.push(['qos', '1']);
  if (k.down > 0) a.push(['down', String(k.down)]);
  if (k.down > 0 && k.downSize !== 12) a.push(['down_size', String(k.downSize)]);
  return a;
}

export interface NodeDef {
  i: number;
  name: string;
  x: number;
  y: number;
  kind: string; // `node` without one; `sink` the gateway's radio; `app`
  sink: boolean;
  sleepy: boolean;
  mayRoute: boolean;
  later: boolean; // added while the network runs
}

/** The nodes of the `node` lines, the first of each name. */
export function nodes(sc: Scenario): NodeDef[] {
  const ks = kinds(sc);
  const firstRun = sc.lines.findIndex((l) => l.cmd.k === 'run');
  const seen = new Set<string>();
  const out: NodeDef[] = [];
  for (const { i, c } of find(sc, 'node')) {
    if (seen.has(c.name)) continue;
    seen.add(c.name);
    const kind = c.kind ?? 'node';
    const sink = kind === 'sink';
    const app = kind === 'app';
    const k = ks.find((x) => x.name === kind);
    const sleepy = !sink && !app && k?.link === 'sleep';
    out.push({
      i,
      name: c.name,
      x: metres(c.x),
      y: metres(c.y),
      kind,
      sink,
      sleepy,
      mayRoute: !sink && !sleepy && (app || k?.link !== 'slot'),
      later: firstRun >= 0 && i > firstRun,
    });
  }
  return out;
}

export interface World {
  i: number; // its line, -1: none (the engine's defaults)
  k: 'world' | 'reset';
  seed: number;
  fading: number; // dB
  exp: number; // ten times the path-loss exponent
}

/** The world: the first `world` or `reset` before the first node. */
export function world(sc: Scenario): World {
  const firstNode = sc.lines.findIndex((l) => l.cmd.k === 'node');
  const at = sc.lines.findIndex(
    (l, i) => (l.cmd.k === 'world' || l.cmd.k === 'reset') && (firstNode < 0 || i < firstNode),
  );
  const c = at >= 0 ? sc.lines[at]!.cmd : null;
  const args = c && (c.k === 'world' || c.k === 'reset') ? c.args : [];
  const exp = args[2] !== undefined ? cnum(args[2]) : 0;
  return {
    i: at,
    k: c?.k === 'reset' ? 'reset' : 'world',
    seed: args[0] !== undefined ? cnum(args[0]) : 1,
    fading: args[1] !== undefined ? cnum(args[1]) : 0,
    // eng_net.c world(): 20..60 taken, anything else the simulator's 30.
    exp: exp >= 20 && exp <= 60 ? exp : 30,
  };
}

/** The battery the current estimate assumes (power battery_mah=), 0: none. */
export function battery(sc: Scenario): number {
  let mah = 0;
  for (const { c } of find(sc, 'power')) {
    for (const [k, v] of c.attrs) if (k === 'battery_mah') mah = cnum(v);
  }
  return mah;
}

/** A free name for a new node of this kind: gw, n1, s19, … */
export function freeName(sc: Scenario, kind: string): string {
  const taken = new Set(find(sc, 'node').map(({ c }) => c.name));
  if (kind === 'sink' && !taken.has('gw')) return 'gw';
  const prefix =
    kind === 'sink' ? 'gw' : kind === 'node' || kind === 'sleepy' ? 'n' : kind.slice(0, 1);
  for (let n = 1; ; n++) if (!taken.has(`${prefix}${n}`)) return `${prefix}${n}`;
}

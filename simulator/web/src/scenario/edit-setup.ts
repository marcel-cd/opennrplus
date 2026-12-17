// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Edits of the setup: the world, the kinds, the `set` lines and the
// battery of the current estimate. What the engine takes only before the
// first node (kinds, settings, `world`) goes there.

import type { Attr, Cmd } from './lines';
import { insert, remove, replace, type Scenario, setupEnd } from './model';
import { type Kind, kindAttrs, kinds, world } from './query';

const firstNode = (sc: Scenario) => {
  const i = sc.lines.findIndex((l) => l.cmd.k === 'node');
  return i >= 0 ? i : setupEnd(sc);
};

/** After the last line of kind k before the first node, else before it. */
function before1stNode(sc: Scenario, k: Cmd['k']): number {
  const end = firstNode(sc);
  let at = -1;
  sc.lines.forEach((l, i) => {
    if (l.cmd.k === k && i < end) at = i;
  });
  return at >= 0 ? at + 1 : end;
}

/** The first line after the comments at the top. */
const afterHead = (sc: Scenario) => {
  const i = sc.lines.findIndex((l) => l.cmd.k !== 'comment');
  return i >= 0 ? i : sc.lines.length;
};

export function setWorld(sc: Scenario, seed: number, fading: number, exp: number): Scenario {
  const w = world(sc);
  const args = [String(seed), String(fading), String(exp)];
  return w.i >= 0
    ? replace(sc, w.i, { k: w.k, args })
    : insert(sc, afterHead(sc), [{ k: 'world', args }]);
}

/** `world` in place of `reset`: the settings file and kinds before it stay. */
export function resetToWorld(sc: Scenario): Scenario {
  const w = world(sc);
  const c = sc.lines[w.i]?.cmd;
  return c?.k === 'reset' ? replace(sc, w.i, { k: 'world', args: c.args }) : sc;
}

export function setKind(sc: Scenario, k: Kind): Scenario {
  const c = sc.lines[k.i]?.cmd;
  if (k.builtin || c?.k !== 'kind') return sc;
  return replace(sc, k.i, { k: 'kind', name: c.name, attrs: kindAttrs(k) });
}

export function addKind(sc: Scenario, name: string): Scenario {
  if (kinds(sc).some((k) => k.name === name)) return sc;
  const attrs: Attr[] = [
    ['link', 'listen'],
    ['size', '12'],
    ['every', '10'],
  ];
  return insert(sc, before1stNode(sc, 'kind'), [{ k: 'kind', name, attrs }]);
}

/** Its `kind` lines go; the page offers it only when no node is of it. */
export function removeKind(sc: Scenario, name: string): Scenario {
  const gone: number[] = [];
  sc.lines.forEach((l, i) => {
    if (l.cmd.k === 'kind' && l.cmd.name === name) gone.push(i);
  });
  return remove(sc, gone);
}

export function setSetting(sc: Scenario, i: number, key: string, value: string): Scenario {
  return sc.lines[i]?.cmd.k === 'set' ? replace(sc, i, { k: 'set', key, value }) : sc;
}

export function addSetting(sc: Scenario, key: string, value: string): Scenario {
  return insert(sc, before1stNode(sc, 'set'), [{ k: 'set', key, value }]);
}

/** The battery (mAh) of the current estimate, 0: none. */
export function setBattery(sc: Scenario, mah: number): Scenario {
  const i = sc.lines.findIndex(
    (l) => l.cmd.k === 'power' && l.cmd.attrs.some(([k]) => k === 'battery_mah'),
  );
  const c = sc.lines[i]?.cmd;
  if (c?.k === 'power') {
    const attrs = c.attrs.map(([k, v]): Attr => (k === 'battery_mah' ? [k, String(mah)] : [k, v]));
    return replace(sc, i, { k: 'power', attrs });
  }
  if (mah <= 0) return sc;
  return insert(sc, before1stNode(sc, 'power'), [
    { k: 'power', attrs: [['battery_mah', String(mah)]] },
  ]);
}

/** Line i goes. */
export function removeLine(sc: Scenario, i: number): Scenario {
  return remove(sc, [i]);
}

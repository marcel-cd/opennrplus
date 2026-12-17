// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Reading and writing the text (doc/simulator/web.org, "Checked by"):
// every example reads and writes back to the same text, every line it
// edits comes out as the engine reads it, and an edit changes only its lines.

import { describe, expect, it } from 'vitest';
import { addNode, moveNode, removeNode, renameNode, setNodeKind } from './edit-nodes';
import { addKind, addSetting, resetToWorld, setBattery, setKind, setWorld } from './edit-setup';
import { addAt, addLimit, setRun } from './edit-steps';
import { EXAMPLES, exampleById } from './examples';
import { format, parse } from './lines';
import { read, type Scenario, write } from './model';
import { kinds, nodes, world } from './query';
import { steps } from './steps';

const text = (id: string) => exampleById(id)!.text;

/** The lines that differ: [line, before, after], by position. */
function changed(a: string, b: string): [number, string, string][] {
  const x = a.split('\n');
  const y = b.split('\n');
  const out: [number, string, string][] = [];
  for (let i = 0; i < Math.max(x.length, y.length); i++) {
    if (x[i] !== y[i]) out.push([i, x[i] ?? '', y[i] ?? '']);
  }
  return out;
}

const edit = (id: string, f: (sc: Scenario) => Scenario) => write(f(read(text(id))));

describe('reading and writing', () => {
  for (const ex of EXAMPLES) {
    it(`${ex.id}: the same text back`, () => {
      expect(write(read(ex.text))).toBe(ex.text);
    });
    it(`${ex.id}: each command line written as it was`, () => {
      for (const l of read(ex.text).lines) {
        if (l.cmd.k === 'blank' || l.cmd.k === 'comment') continue;
        expect(format(parse(l.text))).toBe(l.text.trim().split(/\s+/).join(' '));
      }
    });
  }

  it('keeps a text without a newline at its end, and CRLF lines', () => {
    expect(write(read('node gw 0 0 sink\r\nstart'))).toBe('node gw 0 0 sink\r\nstart');
  });

  it('reads the parts the page edits', () => {
    const sc = read(text('warehouse'));
    expect(world(sc)).toMatchObject({ k: 'world', seed: 21, fading: 0, exp: 45 });
    expect(kinds(sc).find((k) => k.name === 'tag')).toMatchObject({
      link: 'sleep',
      size: 16,
      every: 60,
      qos: true,
      down: 300,
      downSize: 20,
    });
    const ns = nodes(sc);
    expect(ns).toHaveLength(27);
    expect(ns.find((n) => n.name === 't1')).toMatchObject({ sleepy: true, mayRoute: false });
    expect(ns.find((n) => n.name === 'gw')).toMatchObject({ sink: true, x: 2, y: 25 });
    const st = steps(sc);
    expect(st.end).toBe(2_700_000);
    expect(st.list.filter((s) => s.phase === 'forming').map((s) => s.t)).toEqual([0]);
  });
});

describe('an edit changes only its lines', () => {
  it('moves a node: its line', () => {
    const d = changed(
      text('hall30'),
      edit('hall30', (sc) => moveNode(sc, 'n8', 90, 50.25)),
    );
    expect(d).toEqual([[11, 'node n8 94.4 54.2', 'node n8 90 50.3']]);
  });

  it('adds a node: one line after the others, before start', () => {
    const out = edit('line5', (sc) => addNode(sc, 180, 0, 'node').sc);
    const lines = out.split('\n');
    expect(lines.indexOf('node n6 180 0')).toBe(lines.indexOf('start') - 1);
    expect(out.split('\n')).toHaveLength(text('line5').split('\n').length + 1);
  });

  it('a node of a kind, and the gateway', () => {
    const sc = read(exampleById('empty')!.text);
    const a = addNode(sc, 10, 0, 'sleepy');
    expect(a.name).toBe('n1');
    expect(write(a.sc)).toContain('node n1 10 0 sleepy\nstart');
    const b = setNodeKind(a.sc, 'n1', 'node');
    expect(changed(write(a.sc), write(b))).toEqual([[3, 'node n1 10 0 sleepy', 'node n1 10 0']]);
  });

  it('renames a node: its line and the lines that name it', () => {
    const d = changed(
      text('router-dies'),
      edit('router-dies', (sc) => renameNode(sc, 'n2', 'mid')),
    );
    expect(d.map(([, , b]) => b)).toEqual(['node mid 60 12', 'off mid', 'on mid']);
  });

  it('removes a node with its faults', () => {
    const out = edit('router-dies', (sc) => removeNode(sc, 'n2'));
    expect(out).not.toMatch(/\bn2\b/);
    expect(text('router-dies').split('\n').length - out.split('\n').length).toBe(3);
  });

  it('the world, a kind, a setting, the battery', () => {
    expect(
      changed(
        text('warehouse'),
        edit('warehouse', (sc) => setWorld(sc, 3, 6, 45)),
      ),
    ).toEqual([[7, 'world 21 0 45', 'world 3 6 45']]);
    expect(changed(text('hall30'), edit('hall30', resetToWorld))).toEqual([
      [2, 'reset 7 0 45', 'world 7 0 45'],
    ]);
    const tag = kinds(read(text('warehouse'))).find((k) => k.name === 'tag')!;
    expect(
      changed(
        text('warehouse'),
        edit('warehouse', (sc) => setKind(sc, { ...tag, every: 30 })),
      ),
    ).toEqual([
      [
        9,
        'kind tag link=sleep size=16 every=60 qos=1 down=300 down_size=20',
        'kind tag link=sleep size=16 every=30 qos=1 down=300 down_size=20',
      ],
    ]);
    const k = edit('warehouse', (sc) => addKind(sc, 'cam')).split('\n');
    expect(k[10]).toBe('kind cam link=listen size=12 every=10');
    const s = edit('warehouse', (sc) => addSetting(sc, 'mesh.orphan_hold_s', '30')).split('\n');
    expect(s.indexOf('set mesh.orphan_hold_s 30')).toBe(s.indexOf('node gw 2 25 sink') - 1);
    expect(
      changed(
        text('warehouse'),
        edit('warehouse', (sc) => setBattery(sc, 1000)),
      ),
    ).toEqual([[10, 'power battery_mah=2600', 'power battery_mah=1000']]);
  });

  it('a run, a fault in the middle of one, a limit', () => {
    const wh = text('warehouse').split('\n');
    const run = wh.indexOf('run 600000');
    expect(
      changed(
        text('warehouse'),
        edit('warehouse', (sc) => setRun(sc, run, 300_000)),
      ),
    ).toEqual([[run, 'run 600000', 'run 300000']]);
    const f = edit('warehouse', (sc) => addAt(sc, 1_500_000, { k: 'off', name: 's5' })).split('\n');
    const at = f.indexOf('off s5');
    expect(f.slice(at - 1, at + 2)).toEqual(['run 900000', 'off s5', 'run 900000']);
    expect(f.length).toBe(wh.length + 2);
    const l = edit('line5', (sc) => addLimit(sc, 'unlinked', '==', 0)).split('\n');
    expect(l.slice(-3)).toEqual(['report', 'expect unlinked == 0', '']);
  });
});

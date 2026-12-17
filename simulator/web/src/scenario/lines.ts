// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// One line of a scenario: the engine's commands (doc/simulator/engine.org,
// "Commands"), read into what the editor edits and written back. Words
// are split as the engine splits them (spaces, tabs); a line with too few
// words for its command is `other`: the page does not edit it, and the
// engine says why it refuses it.

export type Attr = [key: string, value: string];

export type Cmd =
  | { k: 'blank' }
  | { k: 'comment' }
  | { k: 'world' | 'reset'; args: string[] }
  | { k: 'kind'; name: string; attrs: Attr[] }
  | { k: 'set'; key: string; value: string }
  | { k: 'conf'; text: string }
  | { k: 'power'; attrs: Attr[] }
  | { k: 'node'; name: string; x: string; y: string; kind: string | null; rest: string[] }
  | { k: 'run'; ms: string }
  | { k: 'start' | 'mark' | 'report' | 'unjam' | 'state' }
  | { k: 'off' | 'on'; name: string }
  | { k: 'move'; name: string; x: string; y: string }
  | { k: 'sleepy'; name: string; on: string }
  | { k: 'jam'; ch: string; dbm: string }
  | { k: 'expect'; what: string; op: string; limit: string }
  | { k: 'other'; words: string[] };

export type CmdOf<K extends Cmd['k']> = Extract<Cmd, { k: K }>;

/** The words of a line, as the engine's tokenizer gives them. */
export function words(text: string): string[] {
  return text.split(/[ \t\r\n]+/).filter((w) => w !== '');
}

function attrs(ws: string[]): Attr[] {
  return ws.map((w) => {
    const eq = w.indexOf('=');
    return eq < 0 ? [w, ''] : [w.slice(0, eq), w.slice(eq + 1)];
  });
}

const BARE = new Set(['start', 'mark', 'report', 'unjam', 'state']);

/** What a line says. */
export function parse(text: string): Cmd {
  const w = words(text);
  const [c, a, b, d, e] = w;
  if (c === undefined) return { k: 'blank' };
  if (c.startsWith('#')) return { k: 'comment' };
  if (c === 'world' || c === 'reset') return { k: c, args: w.slice(1) };
  if (c.startsWith('CONFIG_')) return { k: 'conf', text: c };
  if (BARE.has(c)) return { k: c as 'start' };
  if (c === 'power') return { k: 'power', attrs: attrs(w.slice(1)) };
  if (a !== undefined) {
    if (c === 'kind') return { k: 'kind', name: a, attrs: attrs(w.slice(2)) };
    if (c === 'run') return { k: 'run', ms: a };
    if (c === 'off' || c === 'on') return { k: c, name: a };
  }
  if (b !== undefined) {
    if (c === 'set') return { k: 'set', key: a!, value: b };
    if (c === 'sleepy') return { k: 'sleepy', name: a!, on: b };
    if (c === 'jam') return { k: 'jam', ch: a!, dbm: b };
  }
  if (d !== undefined) {
    if (c === 'node') {
      return { k: 'node', name: a!, x: b!, y: d, kind: e ?? null, rest: w.slice(5) };
    }
    if (c === 'move') return { k: 'move', name: a!, x: b!, y: d };
    if (c === 'expect') return { k: 'expect', what: a!, op: b!, limit: d };
  }
  return { k: 'other', words: w };
}

const pairs = (as: Attr[]) => as.map(([k, v]) => (v === '' ? k : `${k}=${v}`));

/** A command as a line: what the page writes for a line it changed. */
export function format(c: Cmd): string {
  switch (c.k) {
    case 'blank':
    case 'comment':
      return '';
    case 'world':
    case 'reset':
      return [c.k, ...c.args].join(' ');
    case 'kind':
      return ['kind', c.name, ...pairs(c.attrs)].join(' ');
    case 'set':
      return `set ${c.key} ${c.value}`;
    case 'conf':
      return c.text;
    case 'power':
      return ['power', ...pairs(c.attrs)].join(' ');
    case 'node':
      return ['node', c.name, c.x, c.y, ...(c.kind === null ? [] : [c.kind]), ...c.rest].join(' ');
    case 'run':
      return `run ${c.ms}`;
    case 'off':
    case 'on':
      return `${c.k} ${c.name}`;
    case 'move':
      return `move ${c.name} ${c.x} ${c.y}`;
    case 'sleepy':
      return `sleepy ${c.name} ${c.on}`;
    case 'jam':
      return `jam ${c.ch} ${c.dbm}`;
    case 'expect':
      return `expect ${c.what} ${c.op} ${c.limit}`;
    case 'other':
      return c.words.join(' ');
    default:
      return c.k;
  }
}

/**
 * A number as the engine reads it (strtoul / strtol with base 0): decimal,
 * 0x hex, a leading 0 octal; the digits up to the first that is not one.
 */
export function cnum(s: string): number {
  const m = /^\s*([+-]?)(0[xX][0-9a-fA-F]+|0[0-7]*|[1-9][0-9]*)/.exec(s);
  if (!m) return 0;
  const body = m[2]!;
  const v = /^0[xX]/.test(body)
    ? Number.parseInt(body.slice(2), 16)
    : body.length > 1 && body.startsWith('0')
      ? Number.parseInt(body, 8)
      : Number.parseInt(body, 10);
  return m[1] === '-' ? -v : v;
}

/** Metres as the engine reads them (mm(): digits, up to three decimals). */
export function metres(s: string): number {
  const m = /^(-?)(\d*)(?:\.(\d{0,3}))?/.exec(s);
  if (!m) return 0;
  const v = Number(m[2] || '0') + Number(`0.${m[3] || '0'}`);
  return m[1] === '-' ? -v : v;
}

/** Metres for a line: at most one decimal, no "-0". */
export function fmtMetres(v: number): string {
  const r = Math.round(v * 10) / 10;
  return String(Object.is(r, -0) ? 0 : r);
}

/** A node's or kind's name the engine takes: up to 11 characters. */
export function validName(s: string): boolean {
  return /^[A-Za-z0-9_-]{1,11}$/.test(s);
}

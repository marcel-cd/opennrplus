// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Two runs side by side: their summaries field by field, their nodes,
// their findings and limits, with what differs and which way is better.

import type { Expect, Finding, NodeResult, Summary } from './events';

export type Better = 'higher' | 'lower' | null;

export interface Field<T> {
  key: keyof T & string;
  label: string;
  better: Better;
  /** Judged only when both have the same of this (more nodes report more). */
  sameAs?: keyof T & string;
}

export const SUMMARY_FIELDS: readonly Field<Summary>[] = [
  { key: 'delivered_pm', label: 'Reports delivered (per mille)', better: 'higher' },
  { key: 'sent', label: 'Reports sent', better: null },
  { key: 'delivered', label: 'Reports delivered', better: 'higher', sameAs: 'sent' },
  { key: 'lost', label: 'Reports lost', better: 'lower' },
  { key: 'dup', label: 'Copies that came again', better: 'lower' },
  { key: 'lat_p50', label: 'Latency, half within (ms)', better: 'lower' },
  { key: 'lat_p95', label: 'Latency, 95 % within (ms)', better: 'lower' },
  { key: 'lat_max', label: 'Latency, longest (ms)', better: 'lower' },
  { key: 'nodes', label: 'Nodes', better: null },
  { key: 'linked', label: 'Nodes linked', better: 'higher', sameAs: 'nodes' },
  { key: 'up_s', label: 'Every node had its way after (s)', better: 'lower' },
  { key: 'routers', label: 'Routers', better: null },
  { key: 'deepest', label: 'Deepest node (hops)', better: null },
  { key: 'problems', label: 'Problems', better: 'lower' },
  { key: 'hints', label: 'Hints', better: 'lower' },
];

export const NODE_FIELDS: readonly Field<NodeResult>[] = [
  { key: 'hops', label: 'Hops', better: null },
  { key: 'parent', label: 'Parent', better: null },
  { key: 'rssi', label: 'Signal (dBm)', better: 'higher' },
  { key: 'got', label: 'Reports delivered', better: 'higher', sameAs: 'sent' },
  { key: 'lost', label: 'Lost', better: 'lower' },
  { key: 'lat_p95', label: 'Latency p95 (ms)', better: 'lower' },
  { key: 'link_losses', label: 'Link losses', better: 'lower' },
  { key: 'ua_off', label: 'Current (µA)', better: 'lower' },
];

export interface Row<T> {
  field: Field<T>;
  a: T[keyof T] | undefined;
  b: T[keyof T] | undefined;
  diff: boolean;
  /** Which of the two is better, when they differ and it can be said. */
  winner: 'a' | 'b' | null;
}

function winner(better: Better, a: unknown, b: unknown, key: string): 'a' | 'b' | null {
  if (better === null || typeof a !== 'number' || typeof b !== 'number' || a === b) return null;
  // up_s -1: not every node had its way — worse than any time.
  if (key === 'up_s' && (a < 0 || b < 0)) return a < 0 ? 'b' : 'a';
  const aWins = better === 'higher' ? a > b : a < b;
  return aWins ? 'a' : 'b';
}

export function rows<T extends object>(fields: readonly Field<T>[], a?: T, b?: T): Row<T>[] {
  return fields.map((field) => {
    const va = a?.[field.key];
    const vb = b?.[field.key];
    const comparable = !field.sameAs || a?.[field.sameAs] === b?.[field.sameAs];
    return {
      field,
      a: va,
      b: vb,
      diff: va !== vb,
      winner: comparable ? winner(field.better, va, vb, field.key) : null,
    };
  });
}

export interface NodePair {
  name: string;
  a?: NodeResult;
  b?: NodeResult;
  rows: Row<NodeResult>[];
  diff: boolean;
}

/** Every node of either, in the order of the first, then those only in the second. */
export function nodePairs(a: NodeResult[], b: NodeResult[]): NodePair[] {
  const names = [...new Set([...a.map((n) => n.name), ...b.map((n) => n.name)])];
  return names.map((name) => {
    const na = a.find((n) => n.name === name);
    const nb = b.find((n) => n.name === name);
    const rs = rows(NODE_FIELDS, na, nb);
    return { name, a: na, b: nb, rows: rs, diff: !na || !nb || rs.some((r) => r.diff) };
  });
}

/** Findings of only one, and of both (by their words). */
export function findingSets(a: Finding[], b: Finding[]) {
  const sa = new Set(a.map((f) => f.s));
  const sb = new Set(b.map((f) => f.s));
  return {
    onlyA: a.filter((f) => !sb.has(f.s)),
    onlyB: b.filter((f) => !sa.has(f.s)),
    both: a.filter((f) => sb.has(f.s)),
  };
}

export interface LimitPair {
  key: string;
  a?: Expect;
  b?: Expect;
}

export function limitPairs(a: Expect[], b: Expect[]): LimitPair[] {
  const key = (e: Expect) => `${e.what} ${e.op} ${e.limit}`;
  const keys = [...new Set([...a.map(key), ...b.map(key)])];
  return keys.map((k) => ({
    key: k,
    a: a.find((e) => key(e) === k),
    b: b.find((e) => key(e) === k),
  }));
}

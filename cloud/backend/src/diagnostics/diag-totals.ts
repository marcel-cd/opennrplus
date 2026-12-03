// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/** The counter sections a node sends as their rise between full rounds. */
const COUNTERS = new Set(['macStats', 'data', 'net']);

interface DeviceTotals {
  seq: number;
  // A round went missing since the last full one: the totals are short.
  approx: boolean;
  totals: Map<string, Record<string, number>>;
}

/**
 * A node's diagnostics as totals (plan 6.2): a full round brings the
 * counters as totals, the rounds between as their rise since the last one —
 * added up here, so every stored row holds totals. A round that went
 * missing (its number skipped) or a start without a full round marks the
 * rows approximate until the next full one. Kept in memory: after a restart
 * of the backend the rows are approximate until the node's next full round.
 */
export class DiagTotals {
  private readonly by = new Map<string, DeviceTotals>();

  /** The stored values of one section of round `seq` of device `key`. */
  apply(
    key: string,
    seq: number,
    full: boolean,
    section: string,
    data: Record<string, unknown>,
  ): { data: Record<string, unknown>; approx: boolean } {
    let t = this.by.get(key);
    if (full) {
      if (!t || t.seq !== seq) t = { seq, approx: false, totals: t?.totals ?? new Map() };
    } else if (!t) {
      t = { seq, approx: true, totals: new Map() };
    } else if (seq !== t.seq) {
      t.approx ||= seq !== t.seq + 1;
      t.seq = seq;
    }
    this.by.set(key, t);
    if (!COUNTERS.has(section)) return { data, approx: false };

    let out: Record<string, number>;
    if (full) {
      out = numbers(data);
    } else {
      const base = t.totals.get(section);
      if (!base) t.approx = true;
      out = { ...(base ?? {}) };
      for (const [k, v] of Object.entries(numbers(data))) out[k] = (out[k] ?? 0) + v;
    }
    t.totals.set(section, out);
    return { data: out, approx: t.approx };
  }
}

function numbers(data: Record<string, unknown>): Record<string, number> {
  const out: Record<string, number> = {};
  for (const [k, v] of Object.entries(data)) if (typeof v === 'number') out[k] = v;
  return out;
}

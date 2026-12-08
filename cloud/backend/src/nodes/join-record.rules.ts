// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's join record in the cloud (plan 2.9, doc/architecture.org J3):
 * the rules without a database. The record is what a gateway's join server
 * needs to send a node changes and new keys; only the gateway that serves
 * the node uses it — its holder. The cloud keeps the newest one and gives
 * it to the gateway that serves the node next.
 */

import type { JoinNodeUplink } from '@opennrplus/shared';

/** A gateway repeats its question at most every 10 minutes; one answer a minute is ample. */
export const NEED_ANSWER_INTERVAL_MS = 60_000;

/** The record's columns emptied: a node that leaves the network leaves none behind. */
export const NO_JOIN_RECORD = {
  joinRecord: null,
  joinRecordGateway: null,
  joinRecordAt: null,
} as const;

export interface RecordReport {
  change: JoinNodeUplink['change'];
  /** The report carries a record. */
  hasRecord: boolean;
  /** The reporting gateway's code. */
  reporter: string;
  /** The code of the gateway that holds the stored record; null: none, or it is gone. */
  holder: string | null;
  /** The cloud has a record of this node. */
  stored: boolean;
}

/**
 * What a report does to the stored record:
 *
 * - `take`:  it replaces the stored one, the reporting gateway is the holder.
 *            A join (admitted, rejoined) made a new record. Keys and record
 *            tell of an update the node answered: the node takes only
 *            numbers above every one it has seen (RFC 8613 7.4), so the
 *            record it just answered under is the newest, whichever gateway
 *            reports it. A sync tells of the copy a gateway has, used or
 *            not: taken from the holder, or when the cloud has none yet or
 *            its holder is gone (a gateway released or replaced).
 * - `stale`: a sync from another gateway than the holder — a copy from
 *            before the node moved on must not replace the holder's.
 * - `none`:  no record in it, or a change that carries none: the stored one
 *            stays as it is.
 */
export function recordVerdict(r: RecordReport): 'take' | 'stale' | 'none' {
  if (!r.hasRecord) return 'none';
  if (r.change === 'admitted' || r.change === 'rejoined') return 'take';
  if (r.change === 'keys' || r.change === 'record') return 'take';
  if (r.change === 'sync') {
    return !r.stored || r.holder == null || r.holder === r.reporter ? 'take' : 'stale';
  }
  return 'none';
}

/**
 * Why a gateway's question for a node's record gets no answer, or null: it
 * is answered only for a node joined in this network, and when the gateway
 * names a Long RD ID (not 0), for the node the registry has under it.
 */
export function needRefusal(
  row: { claimState: string; longRdId: number | null } | undefined,
  longRdId: number,
): string | null {
  if (!row) return 'unknown here';
  if (row.claimState !== 'committed') return `not joined (${row.claimState})`;
  if (longRdId !== 0 && row.longRdId !== longRdId) return 'another Long RD ID than registered';
  return null;
}

/** At most one answer per key (gateway and node) and interval. */
export class NeedLimiter {
  private readonly last = new Map<string, number>();

  constructor(
    private readonly intervalMs = NEED_ANSWER_INTERVAL_MS,
    private readonly maxKeys = 4_000,
  ) {}

  /** True when `key` was not answered within the interval (and notes it now). */
  allow(key: string, nowMs = Date.now()): boolean {
    const at = this.last.get(key);
    if (at !== undefined && nowMs - at < this.intervalMs) return false;
    if (at === undefined && this.last.size >= this.maxKeys) this.prune(nowMs);
    this.last.set(key, nowMs);
    return true;
  }

  // Old entries go first; if all are recent the map starts over (a flood of
  // questions for ever new nodes must not grow it without end).
  private prune(nowMs: number): void {
    for (const [k, at] of this.last) {
      if (nowMs - at >= this.intervalMs) this.last.delete(k);
    }
    if (this.last.size >= this.maxKeys) this.last.clear();
  }
}

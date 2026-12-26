// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { JoinLogItem } from '@opennrplus/shared';

/** The attempts a gateway turned away, one line per node, gateway and reason. */
export interface Refusal {
  eui64: string | null;
  gatewayCode: string | null;
  why: string;
  /** The newest attempt. */
  at: number;
  times: number;
}

/**
 * The join server's reasons (JoinLogEntry.detail of `refused`; the
 * gateway's join_log_why_t, doc/architecture.org J2) in plain words.
 */
const WHY: Record<number, string> = {
  1: 'it came with another key than the one registered or approved for it',
  2: 'joining was closed',
  3: 'the gateway has no room for another node',
  4: 'the gateway has no network yet',
  5: 'it is blocked',
  6: 'it was removed at the gateway, which has not told the cloud yet',
};

export const USED_UP = 'the button window was used up: it lets in one node';

/** Below this a gateway's `t` is its uptime, not unix time. */
const UNIX_FROM = 1_000_000_000;

/** When the entry was written: the gateway's time if it had one, else when it came. */
function when(e: JoinLogItem): number {
  return new Date(e.at ?? e.receivedAt).getTime();
}

/**
 * Closed because the button's window had let a node in: the gateway's
 * last window event before the refusal is the Local window's close, and
 * the entry right after that close is a Local admission (join_window_take
 * writes the close, then the admission). Not when the window's time had
 * run out anyway by the refusal.
 */
function usedUp(e: JoinLogItem, log: JoinLogItem[]): boolean {
  const mine = log.filter((x) => x.gatewayCode === e.gatewayCode);
  const windows = mine
    .filter((x) => x.seq < e.seq && (x.event === 'window_open' || x.event === 'window_closed'))
    .sort((a, b) => b.seq - a.seq);
  const closed = windows[0];
  if (closed?.event !== 'window_closed' || closed.how !== 'local') return false;
  const admitted = mine.find((x) => x.seq === closed.seq + 1);
  if (admitted?.event !== 'admitted' || admitted.detail !== 1) return false;
  const opened = windows.find((x) => x.event === 'window_open' && x.how === 'local');
  if (!opened || opened.detail < 0) return true;
  // The gateway's own clock when both are on the same one; else the cloud's.
  if (opened.t >= UNIX_FROM === e.t >= UNIX_FROM) return e.t < opened.t + opened.detail;
  return when(e) < when(opened) + opened.detail * 1000;
}

/** Why the gateway turned the node away, in plain words. */
export function refusalWhy(e: JoinLogItem, log: JoinLogItem[]): string {
  if (e.event === 'edhoc_failed') return `its proof of identity failed (EDHOC error ${e.detail})`;
  if (e.detail === 2 && usedUp(e, log)) return USED_UP;
  return WHY[e.detail] ?? e.reason ?? `reason ${e.detail}`;
}

/**
 * The attempts refused since `since` (ms) at the gateways named in
 * `codes` (all without), newest first; a node that tried again for the
 * same reason is one line.
 */
export function refusals(
  log: JoinLogItem[],
  since: number,
  codes: Set<string> | null = null,
): Refusal[] {
  const lines = new Map<string, Refusal>();
  for (const e of log) {
    if (e.event !== 'refused' && e.event !== 'edhoc_failed') continue;
    if (codes && !(e.gatewayCode && codes.has(e.gatewayCode))) continue;
    const at = when(e);
    if (at < since) continue;
    const why = refusalWhy(e, log);
    const key = `${e.eui64}|${e.gatewayCode}|${why}`;
    const line = lines.get(key);
    if (line) {
      line.times += 1;
      line.at = Math.max(line.at, at);
    } else {
      lines.set(key, { eui64: e.eui64, gatewayCode: e.gatewayCode, why, at, times: 1 });
    }
  }
  return [...lines.values()].sort((a, b) => b.at - a.at);
}

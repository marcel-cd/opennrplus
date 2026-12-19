// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The engine's events the page reads (doc/simulator/engine.org, "Events"):
// JSON objects, one per line, `ev` naming the event.

export interface Summary {
  t: number;
  span_s: number;
  nodes: number;
  linked: number;
  up_s: number; // -1: not every node had its way yet
  routers: number;
  deepest: number;
  sent: number;
  delivered: number;
  lost: number;
  dup: number;
  delivered_pm: number;
  lat_p50: number;
  lat_p95: number;
  lat_max: number;
  problems: number;
  hints: number;
}

export interface NodeResult {
  name: string;
  kind: string;
  on: boolean;
  hops: number;
  parent: string;
  rssi: number;
  mcs: number;
  router: boolean;
  children: number;
  first_link_s: number;
  link_losses: number;
  unlinked_s: number;
  sent: number;
  got: number;
  lost: number;
  dup: number;
  refused: number;
  lat_p50: number;
  lat_p95: number;
  lat_max: number;
  dl_sent: number;
  dl_got: number;
  dl_lat_avg: number;
  dl_lat_max: number;
  tries_x10: number;
  ra: number;
  ra_noresp: number;
  fwd: number;
  fwd_lost: number;
  tx_ms: number;
  rx_ms: number;
  wakes: number;
  ua_on: number;
  ua_off: number;
  days_on: number;
  days_off: number;
}

export interface Finding {
  level: 'problem' | 'hint';
  s: string;
}

export interface Channel {
  ch: number;
  busy_pm: number;
}

export interface Expect {
  what: string;
  op: string;
  limit: number;
  value: number;
  ok: boolean;
}

/** A node of `state`. */
export interface NodeState {
  name: string;
  x: number; // mm
  y: number;
  on: boolean;
  sink: boolean;
  sleepy: boolean;
  linked: boolean;
  router: boolean;
  parent: string;
  ch: number;
  rssi: number;
  mcs: number;
  children: number;
  sent: number;
  got: number;
  lost: number;
  fwd: number;
}

/** A message of `send` or of an app, as a node got it (`from`: a node or
 * `backend`). The built-in traffic's are `data` events, not these. */
export interface Msg {
  t: number;
  node: string;
  from: string;
  len: number;
  hops: number;
  delay_ms: number; // -1: not known
  qos: number;
  all?: boolean; // sent to every node
}

export type Ev =
  | ({ ev: 'summary' } & Summary)
  | ({ ev: 'result' } & NodeResult)
  | ({ ev: 'finding' } & Finding)
  | ({ ev: 'channel' } & Channel)
  | ({ ev: 'expect'; t: number } & Expect)
  | ({ ev: 'node'; t: number } & NodeState)
  | { ev: 'net'; t: number; nodes: number; linked: number; routers: number }
  | { ev: 'link'; t: number; node: string; up: boolean }
  | { ev: 'parent'; t: number; node: string; parent: string; ch: number; rssi: number }
  | { ev: 'role'; t: number; node: string; router: boolean }
  | { ev: 'err'; t: number; s: string }
  | ({ ev: 'msg' } & Msg)
  | { ev: 'sent'; t: number; node: string; ok: boolean }
  | { ev: 'other'; t?: number };

/** The events of a piece of the engine's output. */
export function parseEvents(text: string): Ev[] {
  const out: Ev[] = [];
  for (const line of text.split('\n')) {
    if (line === '') continue;
    try {
      out.push(JSON.parse(line) as Ev);
    } catch {
      // Not an event: the engine writes only whole lines (eng_out.c).
    }
  }
  return out;
}

/**
 * The margin of a link: how far its signal is above the noise floor
 * (-105 dBm, the simulator's: onrp_sim_cfg_defaults()). The engine calls a
 * link at -95 dBm or below one at the edge of reach (eng_report.c).
 */
export const NOISE_DBM = -105;
export const marginDb = (rssi: number) => rssi - NOISE_DBM;
export type MarginClass = 'good' | 'fair' | 'weak';
export const marginClass = (rssi: number): MarginClass =>
  marginDb(rssi) <= 10 ? 'weak' : marginDb(rssi) < 20 ? 'fair' : 'good';

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, Gateway } from '@opennrplus/shared';
import { childOf, num, type Section, sec, str } from './diag.js';
import { gatewayName } from './nodes.js';

/**
 * Where a node hangs and how well (plan 4.5g): its parent is the FT whose
 * Long RD ID it reports (mac.ftLongId) — a gateway's sink or a router —
 * or, without a round of its own, the FT that lists it as a child
 * (network-model.ts). A parent nobody reports is unknown: then the gateway
 * its data comes through stands in, as before diagnostics.
 */
export type UplinkVia = 'router' | 'gateway' | 'serving' | 'none';

export interface Uplink {
  via: UplinkVia;
  /** Its router (via 'router'). */
  router: { id: string; name: string } | undefined;
  /** Its parent gateway; via a router or unknown: the gateway its data comes through. */
  gateway: Gateway | undefined;
  /**
   * Its parent's view of it (`child`): the gateway radio's, or its
   * router's.
   */
  child: Section | undefined;
  /** RSSI-2 (0.5 dB): ↓ the node hears its parent, ↑ its parent hears it; null: none heard. */
  down: number | null;
  up: number | null;
  /** SNR (0.25 dB) as its parent hears it. */
  snr: number | null;
  profile: string | null;
  lastSeenMs: number | null;
}

/** What uplinkOf reads of a node. */
export interface Hanging {
  device: { id: string };
  name: string;
  longId: number | null;
  parent: number | null;
  live: DiagLive | undefined;
  /** The gateway its data comes through. */
  gateway: Gateway | undefined;
}

/** What uplinkOf reads of a gateway. */
export interface Sink {
  gateway: Gateway;
  radio: DiagLive | undefined;
  sink: number | null;
}

/** 0 is "none heard yet" in the stack's RSSI. */
const rssi = (v: number | null) => (v === 0 ? null : v);

function uplink(
  via: UplinkVia,
  gateway: Gateway | undefined,
  child: Section | undefined,
  n: Hanging,
  router?: Hanging,
): Uplink {
  return {
    via,
    router: router ? { id: router.device.id, name: router.name } : undefined,
    gateway,
    child,
    down: rssi(num(sec(n.live, 'sync'), 'rssi_2')),
    up: rssi(num(child, 'rssi_2')),
    snr: num(child, 'snr'),
    profile: str(child, 'profile'),
    lastSeenMs: num(child, 'lastSeenMs'),
  };
}

/** A node's parent and the link to it; `nodes` and `gateways`: the whole network. */
export function uplinkOf(n: Hanging, nodes: Hanging[], gateways: Sink[]): Uplink {
  if (n.parent != null) {
    const g = gateways.find((x) => x.sink != null && x.sink === n.parent);
    if (g) return uplink('gateway', g.gateway, childOf(g.radio, n.longId), n);
    const r = nodes.find((x) => x !== n && x.longId != null && x.longId === n.parent);
    if (r) return uplink('router', n.gateway, childOf(r.live, n.longId), n, r);
  }
  // Its parent unknown: the gateway its data comes through; a child of
  // that gateway's radio if the radio lists it.
  const s = gateways.find((x) => x.gateway.id === n.gateway?.id);
  const c = childOf(s?.radio, n.longId);
  return uplink(c ? 'gateway' : n.gateway ? 'serving' : 'none', n.gateway, c, n);
}

/** The name of a node's parent: its router, else its gateway. */
export function parentName(u: Uplink): string {
  return u.router ? u.router.name : gatewayName(u.gateway);
}

/** How much a link has above the noise; above 10 dB is comfortable at MCS 3. */
export type Margin = 'strong' | 'good' | 'tight' | 'weak' | 'unknown';

/** SNR in 0.25 dB as a margin class. */
export function marginOf(snr: number | null): Margin {
  if (snr == null) return 'unknown';
  const db = snr / 4;
  if (db >= 20) return 'strong';
  if (db >= 10) return 'good';
  return db >= 5 ? 'tight' : 'weak';
}

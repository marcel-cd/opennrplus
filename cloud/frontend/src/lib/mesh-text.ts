// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { dbm, num, sec, snrDb } from './diag.js';
import { ago, hex32, plural } from './format.js';
import type { Liveness } from './liveness.js';
import type { MeshVertex } from './mesh-graph.js';
import { gatewayName, gatewayOnline } from './nodes.js';
import { marginOf, parentName } from './uplink.js';

/** What Network › Mesh writes on a card, a link and a cell. */

export const LIVENESS_TEXT: Record<Liveness, string> = {
  online: 'Online',
  waiting: 'No report yet',
  offline: 'Offline',
};

const MARGIN_TEXT = {
  strong: 'strong',
  good: 'comfortable',
  tight: 'tight',
  weak: 'weak',
  unknown: 'not reported',
} as const;

/** A vertex's name. */
export function vertexName(v: MeshVertex): string {
  return v.gw ? gatewayName(v.gw.gateway) : (v.node?.name ?? '—');
}

/** Its FT's channel: a gateway's radio, a router's cell. */
export function channelOf(v: MeshVertex): number | null {
  return v.gw ? num(sec(v.gw.radio, 'mac'), 'carrier') : num(v.node?.cell, 'carrier');
}

/** The FT's children as it counts them (mac.children). */
export function childrenOf(v: MeshVertex): number | null {
  return v.gw ? num(sec(v.gw.radio, 'mac'), 'children') : num(v.node?.cell, 'children');
}

/** Its role: gateway, router, else its airtime profile (battery, listening, default). */
export function roleOf(v: MeshVertex): string {
  if (v.kind === 'gateway') return 'gateway';
  if (v.kind === 'router') return 'router';
  return v.node?.up.profile ?? 'node';
}

/** The line under its name. */
export function detailOf(v: MeshVertex, on: boolean): string {
  if (v.gw && !on) return plural(v.gw.nodes.length, 'node');
  if (v.kind !== 'leaf') {
    const c = childrenOf(v);
    return [`channel ${channelOf(v) ?? '—'}`, c == null ? null : plural(c, 'child', 'children')]
      .filter(Boolean)
      .join(' · ');
  }
  return v.node?.model ?? '';
}

/** A link's short label: its margin, else what the node hears; none while assumed. */
export function linkLabel(v: MeshVertex): string | null {
  const u = v.node?.up;
  if (!u || v.link !== 'live') return null;
  const m = marginOf(u.snr);
  if (m === 'unknown') return u.down == null ? null : `↓ ${dbm(u.down)}`;
  return m === 'tight' || m === 'weak' ? `${snrDb(u.snr)} ${m}` : snrDb(u.snr);
}

/** A link in full, for its tooltip. */
export function linkTip(v: MeshVertex): string {
  const u = v.node?.up;
  if (!u || v.link !== 'live')
    return 'Parent not known: drawn under the gateway its data comes through';
  const m = marginOf(u.snr);
  return `↓ ${dbm(u.down)} · ↑ ${dbm(u.up)} · margin ${snrDb(u.snr)} (${MARGIN_TEXT[m]})`;
}

export function cellLabel(v: MeshVertex): string {
  return `Cell · channel ${channelOf(v) ?? '—'}`;
}

/** A vertex's key facts: the hover card shows the first few, the side panel all. */
export function vertexFacts(v: MeshVertex, on: boolean, lv: Liveness | null): [string, string][] {
  if (v.gw) {
    const g = v.gw;
    return [
      ['Status', gatewayOnline(g.gateway) ? 'Online' : 'Offline'],
      ['Channel', on ? String(channelOf(v) ?? '—') : '—'],
      ['Children', on ? String(childrenOf(v) ?? '—') : '—'],
      ['Nodes through it', String(g.nodes.length)],
      ['Last heard', ago(g.gateway.lastSeenAt)],
      ['Long RD ID', hex32(g.sink)],
    ];
  }
  const n = v.node;
  if (!n) return [];
  const u = n.up;
  const live = v.link === 'live';
  const facts: [string, string][] = [
    ['Status', lv ? LIVENESS_TEXT[lv] : '—'],
    [
      'Parent',
      live
        ? `${parentName(u)}${u.router ? ' (router)' : ''}`
        : `not known; data via ${gatewayName(n.gateway)}`,
    ],
    ['Signal ↓ / ↑', `${dbm(u.down)} / ${dbm(u.up)}`],
    ['Margin', u.snr == null ? '—' : `${snrDb(u.snr)}, ${MARGIN_TEXT[marginOf(u.snr)]}`],
    ['Airtime profile', u.profile ?? '—'],
    ['Hops', String(n.hops ?? '—')],
    ['Last heard', ago(n.device.lastSeenAt)],
  ];
  if (v.kind === 'router') {
    facts.push(['Its cell', on ? detailOf(v, on) : '—']);
  }
  // An app that sends none: what shows is its parent's view of it.
  if (on && !n.live) facts.push(['Diagnostics', 'none from this node']);
  facts.push(['Long RD ID', hex32(n.longId)]);
  return facts;
}

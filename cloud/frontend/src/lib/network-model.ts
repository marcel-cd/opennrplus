// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, DiagnosticsState, Gateway } from '@opennrplus/shared';
import { childOf, hostLive, nodeLive, num, radioLive, type Section, sec } from './diag.js';
import { type NodeView, servingGateway } from './nodes.js';
import { type Uplink, uplinkOf } from './uplink.js';

export interface NodeModel extends NodeView {
  /** The gateway its data comes through (servingGateway). */
  gateway: Gateway | undefined;
  live: DiagLive | undefined;
  /** Its parent's view of it (`child`): the gateway radio's, or its router's. */
  child: Section | undefined;
  /**
   * Its Long RD ID; its parent's — as it reports it (live: mac.ftLongId),
   * without a round of its own the FT that lists it as a child — null unknown.
   */
  longId: number | null;
  parent: number | null;
  /** A router: its cell (live `cell`, plan 4.5g). */
  cell: Section | undefined;
  /** Hops to its gateway, along the parents (live). */
  hops: number | null;
  /** Its parent and the link to it (lib/uplink.ts). */
  up: Uplink;
}

export interface GatewayModel {
  gateway: Gateway;
  radio: DiagLive | undefined;
  host: DiagLive | undefined;
  /** The sink's Long RD ID (live). */
  sink: number | null;
  /** The nodes whose data comes through it. */
  nodes: NodeModel[];
}

export interface NetworkModel {
  on: boolean;
  diag: DiagnosticsState | undefined;
  nodes: NodeModel[];
  gateways: GatewayModel[];
}

type Base = Omit<NodeModel, 'child' | 'hops' | 'up'>;

/** Hops along the parents: 1 below a sink, one more per router. */
function hopsOf(n: Base, byId: Map<number, Base>, sinks: Set<number>): number | null {
  let hops = 1;
  for (let p = n.parent; p != null; hops++) {
    if (sinks.has(p)) return hops;
    const up = byId.get(p);
    if (!up || hops > 16) return null;
    p = up.parent;
  }
  return null;
}

/** The network as the pages show it: gateways, their nodes, the live rounds. */
export function buildNetworkModel(
  diag: DiagnosticsState | undefined,
  gws: Gateway[],
  views: NodeView[],
): NetworkModel {
  const base: Base[] = views.map((v) => {
    const live = nodeLive(diag, v.device.id);
    const parent = num(sec(live, 'mac'), 'ftLongId');
    return {
      ...v,
      gateway: servingGateway(v, gws),
      live,
      longId: v.reg?.longRdId ?? null,
      parent: live && parent ? parent : null,
      cell: sec(live, 'cell'),
    };
  });
  const sinks = gws.map((g) => ({
    gateway: g,
    radio: radioLive(diag, g.id),
    sink: num(sec(radioLive(diag, g.id), 'mac'), 'longId'),
  }));
  // A node that sends no diagnostics (an app without them): its parent is
  // the FT that lists it as a child, a gateway's radio or a router.
  for (const n of base) {
    if (n.live || n.longId == null) continue;
    const g = sinks.find((s) => s.sink != null && childOf(s.radio, n.longId));
    const r = base.find((x) => x !== n && x.longId != null && childOf(x.live, n.longId));
    n.parent = g?.sink ?? r?.longId ?? null;
  }
  const byId = new Map(base.filter((n) => n.longId != null).map((n) => [n.longId as number, n]));
  const sinkIds = new Set(sinks.flatMap((g) => (g.sink != null ? [g.sink] : [])));
  const nodes: NodeModel[] = base.map((n) => {
    const up = uplinkOf(n, base, sinks);
    return { ...n, child: up.child, hops: hopsOf(n, byId, sinkIds), up };
  });
  const gateways: GatewayModel[] = sinks.map((s) => ({
    ...s,
    host: hostLive(diag, s.gateway.id),
    nodes: nodes.filter((n) => n.gateway?.id === s.gateway.id),
  }));
  return { on: !!diag?.on, diag, nodes, gateways };
}

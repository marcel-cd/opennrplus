// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, Gateway } from '@opennrplus/shared';
import { childOf, hostLive, nodeLive, num, radioLive, type Section, sec } from '../lib/diag.js';
import { type NodeView, nodeViews } from '../lib/nodes.js';
import { useDevices } from './api/devices.js';
import { useDiagnostics } from './api/diagnostics.js';
import { useGateways } from './api/gateways.js';
import { useRegisteredNodes } from './api/registered-nodes.js';

export interface NodeModel extends NodeView {
  gateway: Gateway | undefined;
  live: DiagLive | undefined;
  /** The gateway radio's view of it (`child`): a child of the gateway. */
  child: Section | undefined;
  /** Its Long RD ID; its parent's (live: mac.ftLongId), null unknown. */
  longId: number | null;
  parent: number | null;
  /** A router: its cell (live `cell`, plan 4.5g). */
  cell: Section | undefined;
  /** Hops to its gateway, along the parents (live). */
  hops: number | null;
}

export interface GatewayModel {
  gateway: Gateway;
  radio: DiagLive | undefined;
  host: DiagLive | undefined;
  /** The sink's Long RD ID (live). */
  sink: number | null;
  nodes: NodeModel[];
}

/** Hops along the parents: 1 below a sink, one more per router. */
function hopsOf(n: NodeModel, byId: Map<number, NodeModel>, sinks: Set<number>): number | null {
  let hops = 1;
  for (let p = n.parent; p != null; hops++) {
    if (sinks.has(p)) return hops;
    const up = byId.get(p);
    if (!up || hops > 16) return null;
    p = up.parent;
  }
  return null;
}

/** The network as the Network tabs show it: gateways, their nodes, the live rounds. */
export function useNetworkModel() {
  const diag = useDiagnostics().data;
  const gws = (useGateways().data ?? []).filter((g) => g.enrolledAt);
  const views = nodeViews(useDevices().data, useRegisteredNodes().data);
  const nodes: NodeModel[] = views.map((v) => {
    const gateway = gws.find((g) => g.code === v.reg?.admittedBy);
    const live = nodeLive(diag, v.device.id);
    const parent = num(sec(live, 'mac'), 'ftLongId');
    return {
      ...v,
      gateway,
      live,
      child: gateway ? childOf(radioLive(diag, gateway.id), v.reg?.longRdId) : undefined,
      longId: v.reg?.longRdId ?? null,
      parent: live && parent ? parent : null,
      cell: sec(live, 'cell'),
      hops: null,
    };
  });
  const gateways: GatewayModel[] = gws.map((g) => ({
    gateway: g,
    radio: radioLive(diag, g.id),
    host: hostLive(diag, g.id),
    sink: num(sec(radioLive(diag, g.id), 'mac'), 'longId'),
    nodes: nodes.filter((n) => n.gateway?.id === g.id),
  }));
  const byId = new Map(nodes.filter((n) => n.longId != null).map((n) => [n.longId as number, n]));
  const sinks = new Set(gateways.flatMap((g) => (g.sink != null ? [g.sink] : [])));
  for (const n of nodes) n.hops = hopsOf(n, byId, sinks);
  return { on: !!diag?.on, diag, nodes, gateways };
}

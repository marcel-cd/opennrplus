// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { bool, num, sec } from './diag.js';
import type { GatewayModel, NetworkModel, NodeModel } from './network-model.js';

/**
 * The mesh as Network › Mesh draws it: one tree per gateway (its root), a
 * node below its parent (plan 4.5g). A node whose parent is not known —
 * diagnostics off, no round of its own yet, a parent not drawn — hangs
 * below the gateway its data comes through, its link marked assumed.
 */
export interface MeshVertex {
  id: string;
  kind: 'gateway' | 'router' | 'leaf';
  /** Its parent's vertex; null: a root. */
  parentId: string | null;
  /** 'live': it reported this parent; 'assumed': drawn under its gateway. */
  link: 'live' | 'assumed' | null;
  node?: NodeModel;
  gw?: GatewayModel;
}

/** A cell: an FT (a gateway's sink or a router) and the nodes it serves, on one channel. */
export interface MeshCell {
  ftId: string;
  kind: 'gateway' | 'router';
  memberIds: string[];
  channel: number | null;
}

export interface MeshGraph {
  vertices: MeshVertex[];
  cells: MeshCell[];
  /** Nodes without a gateway to hang from: not drawn. */
  unplaced: NodeModel[];
}

export const gwVertex = (gatewayId: string) => `gw:${gatewayId}`;
export const nodeVertex = (deviceId: string) => `node:${deviceId}`;

/** Its parent's vertex as it reports it; null: unknown. */
function liveParent(n: NodeModel): string | null {
  if (n.up.via === 'router' && n.up.router) return nodeVertex(n.up.router.id);
  if (n.up.via === 'gateway' && n.up.gateway) return gwVertex(n.up.gateway.id);
  return null;
}

/** Whether a vertex's parents lead to a gateway. */
function reachesRoot(v: MeshVertex, byId: Map<string, MeshVertex>): boolean {
  let p: MeshVertex | undefined = v;
  for (let i = 0; p && i < 64; i++) {
    if (p.parentId == null) return p.kind === 'gateway';
    p = byId.get(p.parentId);
  }
  return false;
}

/** Whether the break is at this vertex: its parent not drawn, or it is on a loop. */
function brokenAt(v: MeshVertex, byId: Map<string, MeshVertex>): boolean {
  if (v.parentId == null) return false;
  let p = byId.get(v.parentId);
  if (!p) return true;
  for (let i = 0; p && i < 64; i++) {
    if (p === v) return true;
    p = p.parentId == null ? undefined : byId.get(p.parentId);
  }
  return false;
}

export function meshGraph(m: Pick<NetworkModel, 'nodes' | 'gateways'>): MeshGraph {
  const byId = new Map<string, MeshVertex>();
  for (const g of m.gateways) {
    const id = gwVertex(g.gateway.id);
    byId.set(id, { id, kind: 'gateway', parentId: null, link: null, gw: g });
  }
  const serving = (n: NodeModel) =>
    n.gateway && byId.has(gwVertex(n.gateway.id)) ? gwVertex(n.gateway.id) : null;
  const drawn: MeshVertex[] = [];
  const unplaced: NodeModel[] = [];
  for (const n of m.nodes) {
    const live = liveParent(n);
    const parentId = live ?? serving(n);
    if (!parentId) {
      unplaced.push(n);
      continue;
    }
    const v: MeshVertex = {
      id: nodeVertex(n.device.id),
      kind: 'leaf',
      parentId,
      link: live ? 'live' : 'assumed',
      node: n,
    };
    byId.set(v.id, v);
    drawn.push(v);
  }
  // A parent not drawn or a loop: below the gateway its data comes through;
  // then what still does not reach a gateway (through one without any).
  const assume = (v: MeshVertex) => {
    v.parentId = serving(v.node as NodeModel);
    v.link = 'assumed';
  };
  for (const v of drawn) if (brokenAt(v, byId)) assume(v);
  for (const v of drawn) if (!reachesRoot(v, byId)) assume(v);
  const kids = (id: string) => drawn.filter((v) => v.parentId === id);
  for (const v of drawn) {
    const n = v.node as NodeModel;
    if (!v.parentId) unplaced.push(n);
    else if (n.cell || bool(n.child, 'ftMode') || kids(v.id).length) v.kind = 'router';
  }
  const vertices = [...byId.values()].filter((v) => v.kind === 'gateway' || v.parentId);
  return { vertices, cells: cellsOf(vertices), unplaced };
}

/** Each FT's cell: its channel and the nodes that reported it as their parent. */
function cellsOf(vertices: MeshVertex[]): MeshCell[] {
  const out: MeshCell[] = [];
  for (const v of vertices) {
    if (v.kind === 'leaf') continue;
    const memberIds = vertices.filter((x) => x.parentId === v.id && x.link === 'live');
    const channel = v.gw ? num(sec(v.gw.radio, 'mac'), 'carrier') : num(v.node?.cell, 'carrier');
    if (channel == null && !memberIds.length) continue;
    out.push({ ftId: v.id, kind: v.kind, memberIds: memberIds.map((x) => x.id), channel });
  }
  return out;
}

/** The topology in one string: the layout is computed again only when it changes. */
export function meshKey(g: MeshGraph): string {
  const v = g.vertices.map((x) => `${x.id}<${x.parentId ?? ''}:${x.link ?? ''}:${x.kind}`);
  const c = g.cells.map((x) => `${x.ftId}=${x.memberIds.length}`);
  return `${v.join('|')}#${c.join('|')}`;
}

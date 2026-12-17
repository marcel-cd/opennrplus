// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { JoinLogItem, PendingClaim } from '@opennrplus/shared';
import type { NodeView } from './nodes.js';

/**
 * The nodes that ask to join at the gateways named in `codes` (all
 * without): waiting for the operator, or approved and joining. One whose
 * gateway is not known shows everywhere.
 */
export function askingNodes(pending: PendingClaim[], codes: Set<string> | null): PendingClaim[] {
  return pending.filter(
    (p) =>
      p.claimState === 'pending_admin' &&
      (!codes || p.gatewayCode == null || codes.has(p.gatewayCode)),
  );
}

/** The nodes admitted since `since` (ms) at the gateways named in `codes`, newest first. */
export function recentJoins(
  nodes: NodeView[],
  since: number,
  codes: Set<string> | null,
): NodeView[] {
  const at = (n: NodeView) => new Date(n.reg?.admittedAt ?? 0).getTime();
  return nodes
    .filter(
      (n) =>
        n.reg?.claimState === 'committed' &&
        at(n) >= since &&
        (!codes || (n.reg.admittedBy != null && codes.has(n.reg.admittedBy))),
    )
    .sort((a, b) => at(b) - at(a));
}

/** A node the network knew that came back: it needed no approval. */
export interface Rejoin {
  node: NodeView;
  gatewayCode: string | null;
  at: number;
}

/**
 * The known nodes that joined again since `since` (ms) at the gateways
 * named in `codes`, newest first, each once. The join log has them: a
 * node's admission stays the first one, so recentJoins() does not.
 */
export function recentRejoins(
  log: JoinLogItem[],
  nodes: NodeView[],
  since: number,
  codes: Set<string> | null,
): Rejoin[] {
  const last = new Map<string, Rejoin>();
  for (const e of log) {
    if (e.event !== 'rejoined' || !e.eui64) continue;
    if (codes && !(e.gatewayCode && codes.has(e.gatewayCode))) continue;
    const at = new Date(e.at ?? e.receivedAt).getTime();
    const node = nodes.find((n) => n.eui64 === e.eui64);
    if (at < since || !node || (last.get(e.eui64)?.at ?? 0) >= at) continue;
    last.set(e.eui64, { node, gatewayCode: e.gatewayCode, at });
  }
  return [...last.values()].sort((a, b) => b.at - a.at);
}

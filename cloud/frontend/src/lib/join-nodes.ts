// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { PendingClaim } from '@opennrplus/shared';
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

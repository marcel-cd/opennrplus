// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NodeView } from './nodes.js';

/** Whether a node's reports come: as the Nodes list, its page and Problems show it. */
export type Liveness = 'reporting' | 'waiting' | 'silent';

/**
 * A node heard since its join reports while it was heard within three of
 * its report intervals, else it is silent. One that has not reported since
 * its join waits — its first report comes within an interval — until two
 * intervals have passed since the join, then it is silent. `intervalS` is
 * the one its gateway gave it at joining (reportIntervalS: the network's,
 * else the gateways' settings file's).
 */
export function nodeLiveness(
  n: Pick<NodeView, 'device' | 'reg'>,
  intervalS: number,
  now = Date.now(),
): Liveness {
  const ms = intervalS * 1000;
  const joined = new Date(n.reg?.admittedAt ?? n.device.createdAt).getTime();
  const seen = n.device.lastSeenAt ? new Date(n.device.lastSeenAt).getTime() : null;
  if (seen != null && seen >= joined) return now - seen < 3 * ms ? 'reporting' : 'silent';
  return now - joined < 2 * ms ? 'waiting' : 'silent';
}

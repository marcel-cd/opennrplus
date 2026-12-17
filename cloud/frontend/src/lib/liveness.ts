// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { NodeView } from './nodes.js';

/** Whether a node is there: as the Nodes list, its page and Problems show it. */
export type Liveness = 'online' | 'waiting' | 'offline';

/**
 * A node heard since its join is online while it was heard within three of
 * its report intervals, else offline. One that said it restarts (an update
 * taken into use) is offline until it is heard again. One that has not
 * reported since its join waits — its first report comes within an
 * interval — until two intervals have passed since the join, then it is
 * offline. `intervalS` is the one its gateway gave it at joining
 * (reportIntervalS: the network's, else the gateways' settings file's).
 * `gatewayUp` false: the gateway its data comes through is offline, so
 * the node cannot be heard and is offline whatever it reported last.
 */
export function nodeLiveness(
  n: Pick<NodeView, 'device' | 'reg'>,
  intervalS: number,
  now = Date.now(),
  gatewayUp = true,
): Liveness {
  if (!gatewayUp) return 'offline';
  const ms = intervalS * 1000;
  const joined = new Date(n.reg?.admittedAt ?? n.device.createdAt).getTime();
  const seen = n.device.lastSeenAt ? new Date(n.device.lastSeenAt).getTime() : null;
  const restart = n.device.offlineSince ? new Date(n.device.offlineSince).getTime() : null;
  if (restart != null && (seen == null || seen <= restart)) return 'offline';
  if (seen != null && seen >= joined) return now - seen < 3 * ms ? 'online' : 'offline';
  return now - joined < 2 * ms ? 'waiting' : 'offline';
}

/** It said it restarts and has not been heard since: offline for that reason. */
export function restarting(n: Pick<NodeView, 'device'>): boolean {
  const restart = n.device.offlineSince ? new Date(n.device.offlineSince).getTime() : null;
  const seen = n.device.lastSeenAt ? new Date(n.device.lastSeenAt).getTime() : null;
  return restart != null && (seen == null || seen <= restart);
}

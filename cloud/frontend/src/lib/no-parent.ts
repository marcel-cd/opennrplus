// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, Gateway } from '@opennrplus/shared';
import { childOf } from './diag.js';
import type { NodeView } from './nodes.js';

/** What the rule reads of a node and of a gateway (lib/network-model.ts). */
export interface ParentNode extends Pick<NodeView, 'device'> {
  gateway: Gateway | undefined;
  live: DiagLive | undefined;
  longId: number | null;
  /** Its parent as its own round names it. */
  parent: number | null;
}
export interface ParentSink {
  gateway: Gateway;
  radio: DiagLive | undefined;
  sink: number | null;
}

const ms = (d: Date | string | null | undefined) => (d ? new Date(d).getTime() : 0);

/**
 * Whether a node is known to have no parent now: with diagnostics on, every
 * FT — a gateway's radio, a router — lists its children each round, and
 * none lists this node. It is not known while something says otherwise:
 * a router sends no rounds (its children are not seen), the node's own
 * round is newer than its parent's (not listed yet), or it was heard since
 * its gateway's last round. A node without a parent cannot be heard,
 * whatever it reported last.
 */
export function noParent(n: ParentNode, all: ParentNode[], sinks: ParentSink[]): boolean {
  const radio = sinks.find((s) => s.gateway.id === n.gateway?.id)?.radio;
  if (!radio || n.longId == null) return false;
  const fts = [...sinks.map((s) => s.radio), ...all.map((x) => x.live)].filter((e) => e != null);
  if (fts.some((e) => childOf(e, n.longId))) return false;
  const routers = fts.flatMap((e) => e.children).filter((c) => c.ftMode === true);
  if (routers.some((c) => !all.find((x) => x.longId === c.longId)?.live)) return false;
  if (n.live) {
    const up =
      sinks.find((s) => s.sink === n.parent)?.radio ?? all.find((x) => x.longId === n.parent)?.live;
    if (!up || ms(n.live.at) > ms(up.at)) return false;
  }
  return ms(n.device.lastSeenAt) <= ms(radio.at);
}

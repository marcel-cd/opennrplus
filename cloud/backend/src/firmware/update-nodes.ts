// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateNode } from '@opennrplus/shared';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { type DeviceRow, devices } from '../db/schema/devices.js';
import { type NodeUpdateRow, nodeUpdates } from '../db/schema/node-updates.js';
import type { QueueNode } from './update-queue.js';

/** A node and its last report on an update, if it sent one. */
export interface NodeRow {
  d: DeviceRow;
  u: NodeUpdateRow | null;
}

/** The process and the file the network carries now. */
export interface CurrentFile {
  processId: number;
  imageId: number;
  hwModel: number;
}

export function nodeRows(db: Db): Promise<NodeRow[]> {
  return db
    .select({ d: devices, u: nodeUpdates })
    .from(devices)
    .leftJoin(nodeUpdates, eq(nodeUpdates.deviceId, devices.id));
}

/* A report counts only for the process and the file it names. */
function onCurrent(u: NodeUpdateRow | null, c: CurrentFile | null): u is NodeUpdateRow {
  return u != null && c != null && u.processId === c.processId && u.imageId === c.imageId;
}

/**
 * The node's report says the file is not its own (doc/stack/update.org,
 * "The node's report"): it is not in it, or it read the file's header
 * (flags bit 1) and the file is another's (bit 0 clear), or it holds the
 * whole file as another's. Of its own model, that is another product's
 * file (or the version it runs): the update does not wait for it (rule
 * O1). A node whose firmware does not set bit 1 is counted until it holds
 * the file or is not in it.
 */
export function notItsFile(
  u: Pick<NodeUpdateRow, 'state' | 'forThisNode' | 'headerRead'>,
): boolean {
  return u.state === 'not_in' || (!u.forThisNode && (u.headerRead || u.state === 'has_file'));
}

/** The nodes as the queue's decision reads them (update-queue.ts). */
export function queueNodes(rows: NodeRow[], c: CurrentFile): QueueNode[] {
  return rows.map(({ d, u }) => {
    const current = onCurrent(u, c);
    const other = current && notItsFile(u);
    return {
      hwModel: d.hwModel,
      firmware: d.firmware,
      hasFile: current && !other && u.state === 'has_file',
      installs: current && u.state === 'installing',
      notItsFile: other,
    };
  });
}

/** The nodes of the current file's model, then the others that pass it on. */
export function updateNodes(rows: NodeRow[], c: CurrentFile | null): UpdateNode[] {
  const nodes: UpdateNode[] = [];
  for (const { d, u } of rows) {
    const current = onCurrent(u, c);
    const mine = c != null && d.hwModel === c.hwModel;
    const other = current && notItsFile(u);
    // Another model's node is listed only while it passes the file on to
    // its children: it holds it, or receives it (past its first block —
    // a node without children leaves after that one).
    const passes =
      current &&
      !u.forThisNode &&
      (u.state === 'has_file' || (u.state === 'receiving' && u.percent > 0));
    if (!mine && !passes) continue;
    nodes.push({
      deviceId: d.id,
      name: d.name ?? d.code,
      hwModel: d.hwModel,
      firmware: d.firmware,
      state: current ? (u.state as UpdateNode['state']) : null,
      percent: current ? u.percent : 0,
      passesOn: !mine,
      notItsFile: mine && other,
      reason: current ? u.reason : null,
      at: current ? u.at : null,
      seenAt: d.lastSeenAt ?? null,
    });
  }
  // Those the update is for first.
  const last = (n: UpdateNode) => Number(n.passesOn || n.notItsFile);
  return nodes.sort((a, b) => last(a) - last(b) || a.name.localeCompare(b.name));
}

/**
 * Every node of the file's model runs its version, or failed (it does not
 * try the same file again), or the file is not its own: the update is done
 * and stays in effect.
 */
export function allDone(nodes: UpdateNode[], version: string): boolean {
  return nodes.every(
    (n) => n.passesOn || n.notItsFile || n.firmware === version || n.state === 'failed',
  );
}

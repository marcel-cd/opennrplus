// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/** TS 103 874-4 Annex A actions of the OTA Control Element. */
export const NONE = 0;
export const BRING = 1; // distribute, do not take into use
export const INSTALL = 2; // distribute and take into use

/** What an update file says in clear about itself. */
export interface QueueFile {
  id: string;
  hwModel: number;
  version: string;
}

/** A node as the queue sees it: what it runs, its last report on the current file. */
export interface QueueNode {
  hwModel: number | null;
  firmware: string | null;
  /** It holds the whole current file. */
  hasFile: boolean;
  /** It takes the current file into use (it held it). */
  installs: boolean;
  /**
   * The current file is not its own: another product's on the same
   * hardware model. The update does not wait for it.
   */
  notItsFile: boolean;
}

export interface QueueState {
  action: number;
  autoInstall: boolean;
  /** The file the network carries now. */
  file: QueueFile | null;
  /** The files that follow and are still stored, in their order. */
  queue: QueueFile[];
  /** Every node of the network. */
  nodes: QueueNode[];
}

export type QueueStep =
  | { kind: 'nothing' }
  /** Tell the nodes to take the current file into use. */
  | { kind: 'install' }
  /** Start this file; `queue` is what follows it. */
  | { kind: 'next'; firmwareId: string; queue: string[] }
  /** No file of the queue has a node to update: empty it. */
  | { kind: 'drop' };

const NOTHING: QueueStep = { kind: 'nothing' };

/** The nodes a file is for: those of its model that do not run its version. */
export function nodesToUpdate<N extends Pick<QueueNode, 'hwModel' | 'firmware'>>(
  f: QueueFile,
  nodes: N[],
): N[] {
  return nodes.filter((n) => n.hwModel === f.hwModel && n.firmware !== f.version);
}

/* The current file is done: the first file of the queue that has a node to update. */
function following(s: QueueState): QueueStep {
  if (s.queue.length === 0) return NOTHING;
  const i = s.queue.findIndex((f) => nodesToUpdate(f, s.nodes).length > 0);
  const f = s.queue[i];
  if (!f) return { kind: 'drop' };
  return { kind: 'next', firmwareId: f.id, queue: s.queue.slice(i + 1).map((q) => q.id) };
}

/**
 * What the backend does by itself in an update for several hardware
 * models, after a node's report, a node's new version or the operator's
 * install (rule O1). The network carries one file at a time, so a file
 * starts only when the file before it is done: every node it is for runs
 * its version, or — once it is taken into use — none of them that holds
 * it still installs it. A node left out (switched off, or it never got
 * the file) or one that failed holds the next model up no more. The
 * operator installs the first file; a later one is installed without
 * asking once every node it is for holds it. A node whose report says the
 * file is not its own is not counted.
 */
export function queueStep(s: QueueState): QueueStep {
  if (!s.file || (s.action !== BRING && s.action !== INSTALL)) return NOTHING;
  const todo = nodesToUpdate(s.file, s.nodes).filter((n) => !n.notItsFile);
  // Every node of the model runs the version: installed, or (while the file
  // is still brought) updated another way.
  if (todo.length === 0) return following(s);
  if (s.action === INSTALL) {
    return todo.some((n) => n.hasFile || n.installs) ? NOTHING : following(s);
  }
  return s.autoInstall && todo.every((n) => n.hasFile) ? { kind: 'install' } : NOTHING;
}

/** Whether a report can change anything: else the nodes need not be read. */
export function queueWaits(s: Pick<QueueState, 'action' | 'autoInstall'>, queued: number): boolean {
  if (s.action !== BRING && s.action !== INSTALL) return false;
  return queued > 0 || (s.action === BRING && s.autoInstall);
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateControlRow } from '../db/schema/update-control.js';
import { NONE } from './update-queue.js';

type Control = Pick<UpdateControlRow, 'firmwareId' | 'action' | 'queue'>;

/**
 * Whether the nodes are offered a file: an update that runs, or a done one
 * that stays in effect. A row without its file offers none, whatever its
 * action says: the nodes cannot get a file that is gone.
 */
export function offersFile<T extends Control>(r: T | null): r is T & { firmwareId: string } {
  return r?.firmwareId != null && r.action !== NONE;
}

/**
 * Why an update file is not deleted, for the operator; null: it can be.
 * The network needs the file until the update ends: a gateway added later
 * gets it, and so does a node that comes back.
 */
export function keptBecause(r: Control | null, id: string): string | null {
  if (!offersFile(r)) return null;
  if (r.firmwareId === id) {
    return 'this file is offered to the nodes: stop the update first, then delete the file';
  }
  if (r.queue.includes(id)) {
    return 'this file waits for its turn in the update: stop the update first, then delete the file';
  }
  return null;
}

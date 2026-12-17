// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The messages between the page and a run's worker.

import type { Chunk } from './exec';
import type { Feed } from './plan';

export interface ToWorker {
  feeds: Feed[];
}

export type FromWorker =
  // Events since the last batch; `done` feeds taken, `ms` simulated.
  | { k: 'batch'; chunks: Chunk[]; done: number; ms: number; bad: number }
  | { k: 'end'; wallMs: number }
  | { k: 'fail'; s: string };

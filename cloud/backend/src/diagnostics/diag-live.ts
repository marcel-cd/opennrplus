// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type DiagLive, type DiagUplink, diagLiveKey } from '@opennrplus/shared';
import { DiagTotals } from './diag-totals.js';

interface Child {
  seq: number;
  data: Record<string, unknown>;
}

/** Rounds a reporter may miss before its values count as old. */
export const DIAG_STALE_ROUNDS = 3;

/**
 * Each reporter's latest diagnostics round, in memory only
 * ("only do realtime"). A node sends every section in a full round and in
 * between only what changed, the counters as their rise: the values are
 * merged, the counters added up (DiagTotals); a section missing from a
 * full round is dropped. The radio's `child`
 * sections come one per child; a child not in the last two rounds is gone.
 * A reporter not heard for DIAG_STALE_ROUNDS intervals is left out of the
 * list (a node flashed with an app that sends none, a gateway gone): its
 * last values are no longer how it is. Its entry stays, for the changes of
 * its next round to go on.
 */
export class DiagLiveStore {
  private readonly by = new Map<string, DiagLive>();
  private readonly children = new Map<string, Map<string, Child>>();
  private totals = new DiagTotals();

  /** One Report; the reporter's entry as it now stands. */
  apply(d: DiagUplink, gatewayId: string, deviceId: string | null): DiagLive {
    const key = diagLiveKey({ source: d.source, gatewayId, deviceId });
    const prev = this.by.get(key);
    const e: DiagLive = {
      source: d.source,
      gatewayId,
      deviceId,
      at: new Date(),
      seq: d.seq,
      rounds: (prev?.rounds ?? 0) + (prev && prev.seq === d.seq ? 0 : 1),
      approx: prev?.approx ?? false,
      // A node's full round holds every section it has: one it sends no
      // more (its `cell`, once it stopped routing) is gone.
      sections: d.source === 'node' && d.full && prev?.seq !== d.seq ? {} : { ...prev?.sections },
      children: [],
    };
    const kids = this.children.get(key) ?? new Map<string, Child>();
    for (const s of d.sections) {
      if (s.section === 'child') {
        kids.set(String(s.data.longId ?? kids.size), { seq: d.seq, data: s.data });
      } else if (d.source === 'node') {
        const t = this.totals.apply(key, d.seq, d.full, s.section, s.data);
        e.approx = t.approx;
        e.sections[s.section] = { ...(e.sections[s.section] ?? {}), ...t.data };
      } else {
        e.sections[s.section] = s.data;
      }
    }
    for (const [id, c] of kids) if (c.seq + 1 < d.seq) kids.delete(id);
    this.children.set(key, kids);
    e.children = [...kids.values()].map((c) => c.data);
    this.by.set(key, e);
    return e;
  }

  /** Every reporter heard in the last `maxAgeMs`. */
  list(maxAgeMs: number, now: number = Date.now()): DiagLive[] {
    return [...this.by.values()].filter((e) => now - e.at.getTime() <= maxAgeMs);
  }

  /** Off: nothing kept. */
  clear(): void {
    this.by.clear();
    this.children.clear();
    this.totals = new DiagTotals();
  }
}

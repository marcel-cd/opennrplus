// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { type DiagLive, type DiagUplink, diagLiveKey } from '@opennrplus/shared';
import { DiagTotals } from './diag-totals.js';

interface Child {
  seq: number;
  data: Record<string, unknown>;
}

/**
 * Each reporter's latest diagnostics round, in memory only (plan 6.3b,
 * "only do realtime"). A node sends every section in a full round and in
 * between only what changed, the counters as their rise: the values are
 * merged, the counters added up (DiagTotals). The radio's `child`
 * sections come one per child; a child not in the last two rounds is gone.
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
      sections: { ...(prev?.sections ?? {}) },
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

  list(): DiagLive[] {
    return [...this.by.values()];
  }

  /** Off: nothing kept. */
  clear(): void {
    this.by.clear();
    this.children.clear();
    this.totals = new DiagTotals();
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { create } from 'zustand';
import { type JoinRequest, statusTime } from '../lib/joining.js';

interface JoinRequests {
  /** By gateway id. */
  requests: Record<string, JoinRequest>;
  ask(gateways: Gateway[], kind: JoinRequest['kind']): void;
  drop(ids: string[]): void;
}

/**
 * The operator's open and close not confirmed yet, by gateway: one store,
 * so that the gateway page's button and the joining panels show the same.
 */
export const useJoinRequests = create<JoinRequests>()((set) => ({
  requests: {},
  ask: (gateways, kind) =>
    set((s) => {
      const at = Date.now();
      const next = { ...s.requests };
      for (const g of gateways) next[g.id] = { kind, at, seen: statusTime(g) };
      return { requests: next };
    }),
  drop: (ids) =>
    set((s) => {
      const next = { ...s.requests };
      for (const id of ids) delete next[id];
      return { requests: next };
    }),
}));

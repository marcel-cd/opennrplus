// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type {
  Gateway,
  GatewayAudit,
  ReorderGatewaysInput,
  UpdateGatewayInput,
} from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { useEffect } from 'react';
import { api } from '../../lib/api.js';
import { getSocket } from '../../lib/socket.js';

export const gatewaysKey = ['gateways'] as const;
const key = gatewaysKey;

/**
 * Patches the gateway caches from the realtime `gateway:update` /
 * `gateway:remove` pushes (heartbeats, added / released, edits), so
 * the Gateways page needs no poll. Mounted by the hooks below, so no
 * listener stays behind once nothing observes the list.
 */
function useGatewaysRealtimeSync() {
  const qc = useQueryClient();
  useEffect(() => {
    const socket = getSocket();

    function onUpdate(g: Gateway) {
      // Patch the list cache: replace if present, otherwise append.
      qc.setQueryData<Gateway[]>(key, (prev) => {
        if (!prev) return prev;
        const idx = prev.findIndex((row) => row.id === g.id);
        if (idx === -1) return [...prev, g];
        const next = prev.slice();
        next[idx] = g;
        return next;
      });
      // Patch the single-row cache (legacy callers + Security/Settings tabs).
      qc.setQueryData<Gateway>([...key, g.id], g);
    }

    function onRemove(payload: { id: string }) {
      qc.setQueryData<Gateway[]>(key, (prev) => prev?.filter((row) => row.id !== payload.id));
      qc.removeQueries({ queryKey: [...key, payload.id], exact: true });
    }

    socket.on('gateway:update', onUpdate);
    socket.on('gateway:remove', onRemove);
    return () => {
      socket.off('gateway:update', onUpdate);
      socket.off('gateway:remove', onRemove);
    };
  }, [qc]);
}

export function useGateways() {
  // Realtime updates replace the periodic poll. TanStack Query's defaults
  // (refetchOnWindowFocus + refetchOnReconnect) cover the recovery cases
  // — sleep / lid-close / socket drop — so a stale cache always converges
  // back to truth on the next user interaction or socket re-handshake.
  useGatewaysRealtimeSync();
  return useQuery({
    queryKey: key,
    queryFn: () => api.get<Gateway[]>('/gateways'),
  });
}

export function useGateway(id: string | undefined) {
  // For callers that don't render the list; the same sync patches this cache.
  useGatewaysRealtimeSync();
  return useQuery({
    queryKey: [...key, id],
    queryFn: () => api.get<Gateway>(`/gateways/${id}`),
    enabled: !!id,
  });
}

export function useGatewayAudit(id: string | undefined) {
  const qc = useQueryClient();
  const auditKey = [...key, id, 'audit'] as const;
  const query = useQuery({
    queryKey: auditKey,
    queryFn: () => api.get<GatewayAudit[]>(`/gateways/${id}/audit`),
    enabled: !!id,
  });

  // Live-prepend new audit rows for this gateway instead of polling.
  useEffect(() => {
    if (!id) return;
    const socket = getSocket();
    function onAudit(row: GatewayAudit) {
      if (row.gatewayId !== id) return;
      qc.setQueryData<GatewayAudit[]>(auditKey, (prev) => {
        const next: GatewayAudit[] = [{ ...row, ts: new Date(row.ts) }, ...(prev ?? [])];
        // Same 200-row cap the backend uses; keeps the cache bounded
        // without dropping recent rows on a long-running session.
        return next.slice(0, 200);
      });
    }
    socket.on('gateway:audit', onAudit);
    return () => {
      socket.off('gateway:audit', onAudit);
    };
  }, [id, qc, auditKey]);

  return query;
}

export function useUpdateGateway() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: ({ id, input }: { id: string; input: UpdateGatewayInput }) =>
      api.patch<Gateway>(`/gateways/${id}`, input),
    onSuccess: () => qc.invalidateQueries({ queryKey: key }),
  });
}

export function useDeleteGateway() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (id: string) => api.delete(`/gateways/${id}`),
    // Gone at once: out of the list and its own queries dropped, not asked
    // for again (that only answers 404). The list is fetched anew without
    // waiting for it.
    onSuccess: (_void, id) => {
      qc.setQueryData<Gateway[]>(key, (prev) => prev?.filter((g) => g.id !== id));
      qc.removeQueries({ queryKey: [...key, id] });
      void qc.invalidateQueries({ queryKey: key, exact: true });
    },
  });
}

export function useReorderGateways() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (input: ReorderGatewaysInput) => api.post<void>('/gateways/reorder', input),
    onMutate: async (input) => {
      await qc.cancelQueries({ queryKey: key });
      const prev = qc.getQueryData<Gateway[]>(key);
      if (prev) {
        const byId = new Map(prev.map((g) => [g.id, g]));
        qc.setQueryData<Gateway[]>(
          key,
          input.ids
            .map((id, i) => {
              const row = byId.get(id);
              return row ? { ...row, sortOrder: i } : undefined;
            })
            .filter((r): r is Gateway => r != null),
        );
      }
      return { prev };
    },
    onError: (_err, _input, ctx) => {
      if (ctx?.prev) qc.setQueryData(key, ctx.prev);
    },
    onSettled: () => qc.invalidateQueries({ queryKey: key }),
  });
}

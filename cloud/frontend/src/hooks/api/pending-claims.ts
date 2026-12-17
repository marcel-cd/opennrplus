// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { PendingClaim } from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

// The backend pushes `cache:invalidate` with this key when a join opens or
// changes state (useRealtimeInvalidate in the admin layout).
export const pendingClaimsKey = ['pending-claims'] as const;

/** `fast`: while joining is open, so a node that asks shows within seconds without the socket. */
export function usePendingClaims(fast = false) {
  return useQuery({
    queryKey: [...pendingClaimsKey],
    queryFn: () => api.get<PendingClaim[]>('/pending-claims'),
    // Fallback while the socket is down; nodes re-poll every 30 s anyway.
    refetchInterval: fast ? 3_000 : 30_000,
  });
}

export function useApproveClaim() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (eui64Hex: string) =>
      api.post<{ ok: true; eui64: string }>(`/devices/${eui64Hex}/approve`, {}),
    onSuccess: () => qc.invalidateQueries({ queryKey: [...pendingClaimsKey] }),
  });
}

export function useRejectClaim() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: ({ eui64Hex, reason }: { eui64Hex: string; reason: string }) =>
      api.post<{ ok: true; eui64: string }>(`/devices/${eui64Hex}/reject`, { reason }),
    onSuccess: () => qc.invalidateQueries({ queryKey: [...pendingClaimsKey] }),
  });
}

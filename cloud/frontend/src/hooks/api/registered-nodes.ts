// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NodeRegistryEntry, RegisterNodeInput } from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

// The backend pushes `cache:invalidate` with this key when the lab
// registers a node or a node's claim state changes.
export const registeredNodesKey = ['registered-nodes'] as const;

/** `fast`: while an approved node joins, so its join shows without the socket. */
export function useRegisteredNodes(fast = false) {
  return useQuery({
    queryKey: [...registeredNodesKey],
    queryFn: () => api.get<NodeRegistryEntry[]>('/registered-nodes'),
    // Fallback while the socket is down.
    refetchInterval: fast ? 3_000 : 30_000,
  });
}

/** The operator registers a node's public key (plan 6.3c, J2 Known). */
export function useRegisterNode() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (input: RegisterNodeInput) =>
      api.post<NodeRegistryEntry>('/registered-nodes', input),
    onSuccess: () => qc.invalidateQueries({ queryKey: [...registeredNodesKey] }),
  });
}

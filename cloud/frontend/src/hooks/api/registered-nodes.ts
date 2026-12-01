// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NodeRegistryEntry } from '@opennrplus/shared';
import { useQuery } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

// The backend pushes `cache:invalidate` with this key when the lab
// registers a node or a node's claim state changes.
export const registeredNodesKey = ['registered-nodes'] as const;

export function useRegisteredNodes() {
  return useQuery({
    queryKey: [...registeredNodesKey],
    queryFn: () => api.get<NodeRegistryEntry[]>('/registered-nodes'),
    // Fallback while the socket is down.
    refetchInterval: 30_000,
  });
}

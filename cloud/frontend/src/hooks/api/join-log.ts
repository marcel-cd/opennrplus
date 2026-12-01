// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { JoinLogItem } from '@opennrplus/shared';
import { useQuery } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

// The backend pushes `cache:invalidate` with this key when a gateway
// reports a new entry of its join log (plan 3.4b).
export const joinLogKey = ['join-log'] as const;

export function useJoinLog() {
  return useQuery({
    queryKey: [...joinLogKey],
    queryFn: () => api.get<JoinLogItem[]>('/join-log'),
    // Fallback while the socket is down.
    refetchInterval: 30_000,
  });
}

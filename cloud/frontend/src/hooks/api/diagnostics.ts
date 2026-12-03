// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  type DiagLive,
  type DiagnosticsChange,
  type DiagnosticsState,
  diagLiveKey,
} from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { useEffect } from 'react';
import { api } from '../../lib/api.js';
import { getSocket } from '../../lib/socket.js';

const key = ['diagnostics'] as const;

/**
 * Diagnostics On / Off and every reporter's latest round (plan 6.3b). The
 * backend pushes each round as it comes (`diag:update`) and invalidates
 * the key on a switch or interval change; nothing is stored.
 */
export function useDiagnostics() {
  const qc = useQueryClient();
  useEffect(() => {
    const socket = getSocket();
    function onUpdate(e: DiagLive) {
      qc.setQueryData<DiagnosticsState>(key, (prev) => {
        if (!prev?.on) return prev;
        const k = diagLiveKey(e);
        const live = prev.live.filter((x) => diagLiveKey(x) !== k);
        return { ...prev, live: [...live, e] };
      });
    }
    socket.on('diag:update', onUpdate);
    return () => {
      socket.off('diag:update', onUpdate);
    };
  }, [qc]);
  return useQuery({
    queryKey: key,
    queryFn: () => api.get<DiagnosticsState>('/diagnostics'),
    // Fallback while the socket is down.
    refetchInterval: (q) => (q.state.data?.on ? 30_000 : false),
  });
}

export function useChangeDiagnostics() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (c: DiagnosticsChange) => api.put<DiagnosticsState>('/diagnostics', c),
    onSuccess: (v) => qc.setQueryData(key, v),
  });
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DiagnosticsStart, DiagnosticsState } from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { API_URL, api } from '../../lib/api.js';

const key = ['diagnostics'] as const;

/** The window and what came in (plan 6.2); every 10 s while it runs. */
export function useDiagnostics() {
  return useQuery({
    queryKey: key,
    queryFn: () => api.get<DiagnosticsState>('/diagnostics'),
    refetchInterval: (q) => (q.state.data?.active ? 10_000 : false),
  });
}

/** On for `seconds` (0: off), a round every `intervalS`. */
export function useStartDiagnostics() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (body: DiagnosticsStart) => api.post<DiagnosticsState>('/diagnostics', body),
    onSuccess: (v) => qc.setQueryData(key, v),
  });
}

/** The download of [from, to] (ISO; none: the last window, else 24 h). */
export function diagnosticsExportUrl(from?: Date): string {
  const q = from ? `?from=${encodeURIComponent(from.toISOString())}` : '';
  return `${API_URL}/api/diagnostics/export${q}`;
}

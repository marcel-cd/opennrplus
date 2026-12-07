// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { AddGatewayInput, FoundGateway, Gateway, PairingCode } from '@opennrplus/shared';
import { type QueryClient, useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api } from '../../lib/api.js';
import { gatewaysKey } from './gateways.js';

const foundKey = ['gateways-found'] as const;

/** The oldest first: the order stays while the gateways keep saying hello. */
function byFirstSeen(rows: FoundGateway[]): FoundGateway[] {
  return [...rows].sort(
    (a, b) =>
      new Date(a.firstSeenAt).getTime() - new Date(b.firstSeenAt).getTime() ||
      a.id.localeCompare(b.id),
  );
}

function drop(qc: QueryClient, id: string): void {
  qc.setQueryData<FoundGateway[]>(foundKey, (prev) => prev?.filter((g) => g.id !== id));
}

/**
 * The gateways that said hello within the last minute and wait to be
 * added (rule G1, plan 2.7). There is no push for them, so the list is
 * asked for every `everyMs` while a page shows it.
 */
export function useFoundGateways(everyMs: number) {
  return useQuery({
    queryKey: foundKey,
    queryFn: () => api.get<FoundGateway[]>('/gateways/found'),
    select: byFirstSeen,
    refetchInterval: everyMs,
    staleTime: 0,
  });
}

/** Add a found gateway: as a new one, or as the new board of an existing one. */
export function useAddFoundGateway() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: ({ id, input }: { id: string; input: AddGatewayInput }) =>
      api.post<Gateway>(`/gateways/found/${id}/add`, input),
    onSuccess: (_gateway, { id }) => {
      drop(qc, id);
      return qc.invalidateQueries({ queryKey: gatewaysKey });
    },
  });
}

/** Hide a found gateway for a day. */
export function useIgnoreFoundGateway() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (id: string) => api.post<void>(`/gateways/found/${id}/ignore`, {}),
    onSuccess: (_void, id) => drop(qc, id),
    onSettled: () => qc.invalidateQueries({ queryKey: foundKey }),
  });
}

/**
 * A one-time pairing code for a gateway in another network. The cloud
 * shows it once: it stays in this page's memory only (no cache after the
 * page is left, no browser storage).
 */
export function usePairingCode() {
  return useMutation({
    mutationFn: (input: AddGatewayInput) => api.post<PairingCode>('/gateways/pairing-code', input),
    gcTime: 0,
  });
}

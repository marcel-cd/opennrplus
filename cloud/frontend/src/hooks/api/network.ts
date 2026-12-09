// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type {
  AirtimeProfileView,
  NetworkConfigChange,
  NetworkConfigView,
  NetworkSettingsView,
} from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

// The backend pushes `cache:invalidate` ['network'] on each change and
// each step of a rekey (plan 3.3, 5.5).
const key = ['network'] as const;

export function useNetwork() {
  return useQuery({ queryKey: key, queryFn: () => api.get<NetworkConfigView>('/network') });
}

export function useChangeNetwork() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (change: NetworkConfigChange) =>
      api.put<NetworkConfigView & { gateways: number }>('/network', change),
    onSuccess: (v) => qc.setQueryData(key, v),
  });
}

/** Change the network's MAC keys (K2): the next pair to every node. */
export function useRekey() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: () => api.post<NetworkConfigView>('/network/rekey', {}),
    onSuccess: (v) => qc.setQueryData(key, v),
  });
}

/** The gateways' airtime profiles as they report them (plan 4.7). */
export function useAirtimeProfiles() {
  return useQuery({
    queryKey: [...key, 'airtime'] as const,
    queryFn: () => api.get<AirtimeProfileView[]>('/network/airtime'),
  });
}

/**
 * What the gateways were built with (plan 4.10b): their settings file,
 * the fixed settings, every key with the file's value and its safe range.
 */
export function useNetworkSettings() {
  return useQuery({
    queryKey: [...key, 'settings'] as const,
    queryFn: () => api.get<NetworkSettingsView>('/network/settings'),
  });
}

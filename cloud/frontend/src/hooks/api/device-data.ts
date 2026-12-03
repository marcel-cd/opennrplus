// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { LatestReading, LedSetInput, NodeEventItem, SensorReading } from '@opennrplus/shared';
import { useMutation, useQuery } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

// The backend pushes `cache:invalidate` with these keys on each new
// reading or event of the device (NodeDataService, plan 5.3).

export function useDeviceReadings(deviceId: string, hours = 24) {
  return useQuery({
    queryKey: ['device-readings', deviceId, hours],
    queryFn: () => api.get<SensorReading[]>(`/devices/${deviceId}/readings?hours=${hours}`),
  });
}

export function useDeviceEvents(deviceId: string) {
  return useQuery({
    queryKey: ['device-events', deviceId],
    queryFn: () => api.get<NodeEventItem[]>(`/devices/${deviceId}/events`),
  });
}

/** The node's RGB LED (OnrpLedSet through its gateway). */
export function useSetLed(deviceId: string) {
  return useMutation({
    mutationFn: (led: LedSetInput) => api.post<{ ok: true }>(`/devices/${deviceId}/led`, led),
  });
}

/** Every node's latest reading and its count of 24 h (plan 6.3c). */
export function useLatestReadings() {
  return useQuery({
    queryKey: ['device-readings', 'latest'],
    queryFn: () => api.get<LatestReading[]>('/readings/latest'),
    refetchInterval: 60_000,
  });
}

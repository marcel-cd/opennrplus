// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device, UpdateDeviceInput } from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { useEffect } from 'react';
import { api } from '../../lib/api.js';
import { getSocket } from '../../lib/socket.js';

const key = ['devices'] as const;

/**
 * Patches the device caches from the realtime `device:update` (status
 * reports, renames, join commits) and `device:remove` (release) pushes.
 */
function useDevicesRealtimeSync() {
  const qc = useQueryClient();
  useEffect(() => {
    const socket = getSocket();

    function onUpdate(d: Device) {
      qc.setQueryData<Device[]>(key, (prev) => {
        if (!prev) return prev;
        const idx = prev.findIndex((row) => row.id === d.id);
        if (idx === -1) return [...prev, d];
        const next = prev.slice();
        next[idx] = d;
        return next;
      });
      qc.setQueryData<Device>([...key, d.id], d);
    }

    function onRemove(payload: { id: string }) {
      qc.setQueryData<Device[]>(key, (prev) => prev?.filter((row) => row.id !== payload.id));
      qc.removeQueries({ queryKey: [...key, payload.id], exact: true });
    }

    socket.on('device:update', onUpdate);
    socket.on('device:remove', onRemove);
    return () => {
      socket.off('device:update', onUpdate);
      socket.off('device:remove', onRemove);
    };
  }, [qc]);
}

export function useDevices() {
  useDevicesRealtimeSync();
  return useQuery({ queryKey: key, queryFn: () => api.get<Device[]>('/devices') });
}

export function useDevice(id: string | undefined) {
  useDevicesRealtimeSync();
  return useQuery({
    queryKey: [...key, id],
    queryFn: () => api.get<Device>(`/devices/${id}`),
    enabled: !!id,
  });
}

export function useUpdateDevice() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: ({ id, input }: { id: string; input: UpdateDeviceInput }) =>
      api.patch<Device>(`/devices/${id}`, input),
    onSuccess: () => qc.invalidateQueries({ queryKey: key }),
  });
}

// Releases the node: it has to join again and be approved.
export function useDeleteDevice() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (id: string) => api.delete(`/devices/${id}`),
    onSuccess: () => {
      qc.invalidateQueries({ queryKey: key });
      // A released node is unclaimed again in the registry.
      qc.invalidateQueries({ queryKey: ['registered-nodes'] });
    },
  });
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage, UpdateStatus } from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

export const firmwareKey = ['firmware'] as const;
// The backend pushes `cache:invalidate` with this key on every node report.
export const updatesKey = ['updates'] as const;

/** The firmware files uploaded, newest first. */
export function useFirmwareImages() {
  return useQuery({
    queryKey: [...firmwareKey],
    queryFn: () => api.get<FirmwareImage[]>('/firmware'),
  });
}

export function useUploadFirmware() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: ({ file, note }: { file: File; note: string }) =>
      api.postBytes<FirmwareImage>(
        `/firmware${note.trim() ? `?note=${encodeURIComponent(note.trim())}` : ''}`,
        file,
      ),
    onSuccess: () => qc.invalidateQueries({ queryKey: [...firmwareKey] }),
  });
}

export function useDeleteFirmware() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (id: string) => api.delete(`/firmware/${id}`),
    onSuccess: () => qc.invalidateQueries({ queryKey: [...firmwareKey] }),
  });
}

/** Where the update in the network stands: its step, each node, each gateway. */
export function useUpdateStatus() {
  return useQuery({
    queryKey: [...updatesKey, 'status'],
    queryFn: () => api.get<UpdateStatus>('/updates/status'),
    refetchInterval: 5_000, // fallback while the socket is down
  });
}

function useUpdateStep<T>(fn: (v: T) => Promise<UpdateStatus>) {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: fn,
    onSuccess: (s) => qc.setQueryData([...updatesKey, 'status'], s),
  });
}

/** Step 1: bring the files to the nodes, one hardware model after the other. */
export const useStartUpdate = () =>
  useUpdateStep((firmwareIds: string[]) =>
    api.post<UpdateStatus>('/updates/start', { firmwareIds }),
  );
/** Step 2: every node installs it; the models that follow install by themselves. */
export const useInstallUpdate = () =>
  useUpdateStep((evenIfMissing: boolean) =>
    api.post<UpdateStatus>('/updates/install', { evenIfMissing }),
  );
export const useStopUpdate = () =>
  useUpdateStep((_: undefined) => api.post<UpdateStatus>('/updates/stop', {}));

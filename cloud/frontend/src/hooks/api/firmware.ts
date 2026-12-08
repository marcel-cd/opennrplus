// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage } from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

export const firmwareKey = ['firmware'] as const;

/** The node firmware images uploaded (plan 7.1d), newest first. */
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

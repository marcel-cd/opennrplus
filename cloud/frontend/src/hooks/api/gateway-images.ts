// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway, GatewayImage } from '@opennrplus/shared';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api } from '../../lib/api.js';
import { gatewaysKey } from './gateways.js';

export const gatewayImagesKey = ['gateway-images'] as const;

/** The gateway images uploaded, newest first. */
export function useGatewayImages() {
  return useQuery({
    queryKey: [...gatewayImagesKey],
    queryFn: () => api.get<GatewayImage[]>('/gateway-images'),
  });
}

/** gateway-<version>.bin of the gateway's build. */
export function useUploadGatewayImage() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (file: File) => api.postBytes<GatewayImage>('/gateway-images', file),
    onSuccess: () => qc.invalidateQueries({ queryKey: [...gatewayImagesKey] }),
  });
}

export function useDeleteGatewayImage() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: (id: string) => api.delete(`/gateway-images/${id}`),
    onSuccess: () => qc.invalidateQueries({ queryKey: [...gatewayImagesKey] }),
  });
}

/**
 * Sends a gateway an image; the answer is the gateway with its update at
 * `sent`, what it says then comes with the realtime `gateway:update`.
 */
export function useStartGatewayUpdate() {
  const qc = useQueryClient();
  return useMutation({
    mutationFn: ({ gatewayId, imageId }: { gatewayId: string; imageId: string }) =>
      api.post<Gateway>(`/gateways/${gatewayId}/update`, { imageId }),
    onSuccess: (g) => {
      qc.setQueryData<Gateway[]>(gatewaysKey, (prev) => prev?.map((x) => (x.id === g.id ? g : x)));
      qc.setQueryData<Gateway>([...gatewaysKey, g.id], g);
    },
  });
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { OpenJoiningInput } from '@opennrplus/shared';
import { useMutation } from '@tanstack/react-query';
import { api } from '../../lib/api.js';

/**
 * Joining opened by the operator (plan 3.4d2) at a gateway, or at every
 * gateway (`gatewayId` null). The gateway's next status, sent at once, shows
 * it in the gateway list (realtime `gateway:update`).
 */
export function useOpenJoining(gatewayId: string | null) {
  return useMutation({
    mutationFn: (input: OpenJoiningInput) =>
      api.post<{ ok: true }>(gatewayId ? `/gateways/${gatewayId}/joining` : '/joining', input),
  });
}

export function useCloseJoining(gatewayId: string | null) {
  return useMutation({
    mutationFn: () =>
      api.post<{ ok: true }>(
        gatewayId ? `/gateways/${gatewayId}/joining/close` : '/joining/close',
        {},
      ),
  });
}

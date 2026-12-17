// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { useQueryClient } from '@tanstack/react-query';
import { useEffect } from 'react';
import {
  closable,
  type JoinState,
  joiningOpen,
  joiningState,
  requestDone,
} from '../lib/joining.js';
import { gatewaysKey, useGateways } from './api/gateways.js';
import { useCloseJoining, useOpenJoining } from './api/joining.js';
import { useJoinRequests } from './useJoinRequests.js';
import { useNow } from './useNow.js';

export interface JoiningAt {
  gateway: Gateway;
  state: JoinState;
}

/** The joining window offered first: a Thingy without a network looks every 10 minutes. */
export const DEFAULT_OPEN_S = 900;

/**
 * Joining at one gateway (`gatewayId`) or at every gateway (null): each
 * one's state, counted down every second, and the operator's open and
 * close (J2 Remote).
 */
export function useJoining(gatewayId: string | null) {
  const qc = useQueryClient();
  const gateways = (useGateways().data ?? []).filter(
    (g) => g.enrolledAt && (gatewayId == null || g.id === gatewayId),
  );
  const { requests, ask, drop } = useJoinRequests();
  const now = useNow();
  const openCmd = useOpenJoining(gatewayId);
  const closeCmd = useCloseJoining(gatewayId);
  const at: JoiningAt[] = gateways.map((g) => ({
    gateway: g,
    state: joiningState(g, requests[g.id], now),
  }));

  // Confirmed requests are done; the status speaks for itself from then on.
  const done = gateways.filter((g) => {
    const r = requests[g.id];
    return r != null && requestDone(g, r, now);
  });
  const doneKey = done.map((g) => g.id).join(',');
  useEffect(() => {
    if (doneKey) drop(doneKey.split(','));
  }, [doneKey, drop]);

  // While a gateway's word is awaited the list is asked for too: the
  // socket that pushes its status may be down.
  const waiting = at.some((a) => a.state.kind === 'opening' || a.state.kind === 'closing');
  useEffect(() => {
    if (!waiting) return;
    const timer = setInterval(
      () => void qc.invalidateQueries({ queryKey: gatewaysKey, exact: true }),
      3_000,
    );
    return () => clearInterval(timer);
  }, [waiting, qc]);

  const fail = () => drop(gateways.map((g) => g.id));
  return {
    at,
    /** The codes of the gateways in scope; null: every gateway. */
    codes: gatewayId == null ? null : new Set(gateways.map((g) => g.code)),
    /** Nodes can ask somewhere in scope, now or in a moment. */
    open: at.some((a) => joiningOpen(a.state)),
    /** The operator's window is open or opening somewhere in scope. */
    closable: at.some((a) => closable(a.state)),
    /** Somewhere in scope it can be opened: not open for the operator, or not confirmed in time. */
    canOpen: at.some((a) => !closable(a.state) || (a.state.kind === 'opening' && a.state.late)),
    busy: openCmd.isPending || closeCmd.isPending,
    error: (openCmd.error ?? closeCmd.error)?.message ?? null,
    openFor: (seconds: number | null) => {
      ask(gateways, 'open');
      closeCmd.reset();
      openCmd.mutate({ seconds }, { onError: fail });
    },
    close: () => {
      // Only where it is open: a gateway sends no status for a close that changes nothing.
      ask(
        at.filter((a) => closable(a.state)).map((a) => a.gateway),
        'close',
      );
      openCmd.reset();
      closeCmd.mutate(undefined, { onError: fail });
    },
  };
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device, NodeEventItem } from '@opennrplus/shared';
import { ago, plural } from './format.js';

/**
 * The way of a node's last message, as its gateway told it: "2 hops, 643 ms"
 * — the hops to the gateway (1: straight to it) and how long the message
 * was on its way. Only what is known; null when the gateway told neither.
 */
export function messageWayText(d: Pick<Device, 'lastHopCount' | 'lastDelayMs'>): string | null {
  const parts: string[] = [];
  if (d.lastHopCount != null) parts.push(plural(d.lastHopCount, 'hop'));
  if (d.lastDelayMs != null) parts.push(delayText(d.lastDelayMs));
  return parts.length ? parts.join(', ') : null;
}

/** 643 → "643 ms", 1250 → "1.3 s". */
function delayText(ms: number): string {
  return ms < 1000 ? `${ms} ms` : `${(ms / 1000).toFixed(1)} s`;
}

export const EVENT_KIND: Record<NodeEventItem['kind'], string> = {
  button: 'Button pressed',
  motion: 'Motion',
};

/**
 * Said beside an event whose node no longer knew when it happened (it
 * restarted before it could send it): the time shown is the arrival's.
 */
export const EVENT_TIME_NOT_KNOWN = 'time of the event not known, received then';

/** An event and how long ago: "button, 12 s ago"; its arrival where its own time is not known. */
export function lastEventText(e: Omit<NodeEventItem, 'id'> | undefined): string {
  if (!e) return '—';
  return e.timeKnown
    ? `${e.kind}, ${ago(e.ts)}`
    : `${e.kind}, received ${ago(e.ts)} (time of the event not known)`;
}

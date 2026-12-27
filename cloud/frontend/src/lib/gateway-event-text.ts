// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { GatewayAudit } from '@opennrplus/shared';

const text = (v: unknown): string | null => (typeof v === 'string' && v !== '' ? v : null);

/**
 * A gateway's start in plain words. Its boot event says the firmware, the
 * cloud's reason (poweron, reset, watchdog, ota), and from 0.5.2 the chip's
 * own cause (`reset`) and, after a crash, where it happened (`crash`) and
 * in which firmware when that is not the one running now (`crash_of`: a
 * new one that crashed on its trial, told by the old one).
 */
function bootText(d: Record<string, unknown>): string {
  const fw = text(d.firmware);
  const on = fw ? ` (${fw})` : '';
  const crash = text(d.crash);
  const reset = text(d.reset);
  const crashOf = text(d.crash_of);
  if (crash && crashOf) return `back${on} after ${crashOf} crashed: ${crash}`;
  if (crash) return `restarted after a crash${on}: ${crash}`;
  if (d.reason === 'ota') return `started ${fw ?? 'a new firmware'} after an update`;
  if (reset === 'brownout') return `restarted${on}: its supply dropped`;
  if (reset === 'panic') return `restarted after a crash${on}`;
  if (reset?.endsWith('watchdog')) return `restarted by its ${reset}${on}`;
  if (reset === 'poweron' || (!reset && d.reason === 'poweron')) return `switched on${on}`;
  if (!reset && d.reason === 'watchdog') return `restarted after a crash or by a watchdog${on}`;
  return `restarted${on}`;
}

/** One of a gateway's events as the page's line: a start says why. */
export function gatewayEventText(a: Pick<GatewayAudit, 'event' | 'detail'>): string {
  if (a.event === 'boot') return bootText(a.detail);
  return a.event.replace(/_/g, ' ');
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { GatewayUpdate } from '@opennrplus/shared';
import type { Tone } from '../components/ui/Page.js';

/** After this long without a word, an update under way counts as stuck (the cloud's limit). */
export const UNDER_WAY_MS = 15 * 60_000;

// The gateway's reasons (doc/gateway/update.org, "Events") in plain words.
const REFUSED: Record<string, string> = {
  'wrong project': 'it is not a gateway image',
  'too big': 'it is too big for its slot',
  busy: 'another image was coming in',
  'write failed': 'writing it to flash failed',
  'check failed': 'the image did not pass its check',
};
const ROLLED_BACK: Record<string, string> = {
  radio: 'its radio did not take the new radio image',
  'host link': 'the link to its radio did not come up',
  cloud: 'it did not reach the cloud',
  'did not start': 'it did not start',
};

/** A gateway's last update in plain words, and its tone; null: none yet. */
export function gatewayUpdateText(
  u: GatewayUpdate | null,
  now: number = Date.now(),
): { text: string; tone: Tone } | null {
  if (!u) return null;
  const v = u.version ?? 'the new image';
  const stuck = now - new Date(u.at).getTime() >= UNDER_WAY_MS;
  const quiet = (what: string) =>
    stuck ? { text: `${what}, then no word for 15 min`, tone: 'warn' as const } : null;
  switch (u.state) {
    case 'sent':
      return quiet(`${v} sent`) ?? { text: `${v} sent, waiting for the gateway`, tone: 'live' };
    case 'not_sent':
      return { text: `${v} not sent: ${u.reason ?? 'the broker did not take it'}`, tone: 'err' };
    case 'receiving':
      return quiet(`Receiving ${v}`) ?? { text: `Receiving ${v}`, tone: 'live' };
    case 'stored':
      return quiet(`${v} stored`) ?? { text: `${v} stored, restarting into it`, tone: 'live' };
    case 'trial':
      return (
        quiet(`Trying ${v}`) ?? {
          text: `Trying ${v}${u.from ? ` (was ${u.from})` : ''}: keeps it once radio and cloud are up`,
          tone: 'live',
        }
      );
    case 'good':
      return { text: `Updated to ${v}`, tone: 'ok' };
    case 'refused':
      return {
        text: `Refused ${v}: ${REFUSED[u.reason ?? ''] ?? u.reason ?? 'no reason given'}`,
        tone: 'err',
      };
    case 'rolled_back':
      return {
        text: `${v} failed, ${ROLLED_BACK[u.reason ?? ''] ?? u.reason ?? 'no reason given'}${u.radio ? ` (${u.radio})` : ''}: back on ${u.running ?? 'its old image'}`,
        tone: 'err',
      };
  }
}

/** Whether the gateway is still at its update: no new one goes to it then. */
export function updateUnderWay(u: GatewayUpdate | null, now: number = Date.now()): boolean {
  if (!u || !['sent', 'receiving', 'stored', 'trial'].includes(u.state)) return false;
  return now - new Date(u.at).getTime() < UNDER_WAY_MS;
}

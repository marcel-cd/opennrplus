// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  GATEWAY_ONLINE_THRESHOLD_MS,
  type GatewayUpdate,
  GatewayUpdateState,
  gatewayImageMismatch,
} from '@opennrplus/shared';

/**
 * How long a gateway's update counts as under way after its last word
 * (doc/gateway/update.org, "The cloud"): longer than the image takes to
 * come and the gateway's trial (10 min) to end.
 */
export const UPDATE_UNDER_WAY_MS = 15 * 60_000;

/**
 * The states in which the gateway is still at it. `sent` too: the file is
 * on its way, and a second one would only be refused as busy.
 */
const UNDER_WAY: ReadonlySet<GatewayUpdateState> = new Set([
  'sent',
  'receiving',
  'stored',
  'trial',
]);

export interface UpdateTarget {
  code: string;
  lastSeenAt: Date | string | null;
  update: GatewayUpdate | null;
  /** The model of its hello, and the one its status reports. */
  hwModel: number | null;
  reportedHwModel: number | null;
}

/**
 * Why a gateway cannot be sent an image for `chip` now, null when it can:
 * the image is for another host chip than its model has (the one it
 * reports, else its hello's), it is offline (no status within
 * GATEWAY_ONLINE_THRESHOLD_MS), or its last update is under way and its
 * last word is younger than UPDATE_UNDER_WAY_MS.
 */
export function updateRefusal(g: UpdateTarget, chip: string, now: Date): string | null {
  const misfit = gatewayImageMismatch(chip, g.reportedHwModel || g.hwModel);
  if (misfit) return `${g.code}: ${misfit}`;
  const seen = g.lastSeenAt ? new Date(g.lastSeenAt).getTime() : null;
  if (seen == null || now.getTime() - seen > GATEWAY_ONLINE_THRESHOLD_MS) {
    return `${g.code} is offline: an update goes only to a gateway that is connected`;
  }
  const u = g.update;
  if (u && UNDER_WAY.has(u.state)) {
    const ageMs = now.getTime() - new Date(u.at).getTime();
    if (ageMs < UPDATE_UNDER_WAY_MS) {
      const min = Math.floor(ageMs / 60_000);
      return `${g.code} is still at its update to ${u.version ?? 'a new image'} (${u.state.replace('_', ' ')} ${min} min ago): wait until it ends, at most 15 min`;
    }
  }
  return null;
}

function text(v: unknown): string | null {
  return typeof v === 'string' && v.length > 0 ? v.slice(0, 64) : null;
}

/**
 * A gateway's TYPE_OTA_PROGRESS JSON as its last update
 * (doc/gateway/update.org, "Events"): `state`, `version`, `from` and
 * `radio` (trial), `running` and `reason` (rolled_back), `reason` (refused). Null for a
 * state the cloud does not know, or one of the cloud's own.
 */
export function updateFromProgress(
  payload: Record<string, unknown>,
  at: Date,
): GatewayUpdate | null {
  const state = GatewayUpdateState.safeParse(payload.state);
  if (!state.success || state.data === 'sent' || state.data === 'not_sent') return null;
  return {
    state: state.data,
    version: text(payload.version),
    from: text(payload.from),
    running: text(payload.running),
    reason: text(payload.reason),
    radio: text(payload.radio),
    at,
  };
}

/** The cloud's own word: the image went to the broker, or the broker did not take it. */
export function cloudUpdate(
  state: 'sent' | 'not_sent',
  version: string,
  at: Date,
  reason: string | null = null,
): GatewayUpdate {
  return { state, version, from: null, running: null, reason, radio: null, at };
}

/**
 * A rollback after the trial of the same version keeps what that trial
 * said of the radio: the old image that reports it cannot know.
 */
export function withTrialRadio(u: GatewayUpdate, last: GatewayUpdate | null): GatewayUpdate {
  if (u.state !== 'rolled_back' || u.radio || !last?.radio) return u;
  if (last.state !== 'trial' || last.version !== u.version) return u;
  return { ...u, radio: last.radio };
}

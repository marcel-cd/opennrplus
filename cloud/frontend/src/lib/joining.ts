// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway, JoinHow } from '@opennrplus/shared';
import { clock } from './format.js';

/**
 * Joining at a gateway as the panel shows it (doc/architecture.org J2).
 * The truth is the gateway's status (`joiningLeftSec`, `joiningHow`,
 * pushed by `gateway:update`); the operator's click is only a request
 * until a status after it shows the change.
 */

/** The operator's open or close, until the gateway's status shows it. */
export interface JoinRequest {
  kind: 'open' | 'close';
  /** When it was sent: ms, the browser's clock. */
  at: number;
  /** The time of the gateway's last status then (ms); a later one can confirm it. */
  seen: number | null;
}

export type JoinState =
  | { kind: 'closed' }
  | { kind: 'opening' | 'closing'; late: boolean }
  /** `left`: seconds, null until closed. */
  | { kind: 'open'; how: JoinHow; left: number | null };

/** Without the gateway's word within this, the panel asks whether it is online. */
export const CONFIRM_MS = 10_000;
/** A request not confirmed by then is let go: the status is shown as it is. */
export const REQUEST_MAX_MS = 120_000;

export type JoiningGateway = Pick<Gateway, 'joiningLeftSec' | 'joiningHow' | 'lastSeenAt'>;

/** The time of the gateway's last status, ms; null before its first. */
export function statusTime(g: Pick<Gateway, 'lastSeenAt'>): number | null {
  return g.lastSeenAt ? new Date(g.lastSeenAt).getTime() : null;
}

/**
 * Seconds left now, counted from the status that carried them: 0 closed,
 * null until closed. The gateway closes the window itself when its time
 * is up; its next status says so.
 */
export function joiningLeft(g: JoiningGateway, now: number): number | null {
  const s = g.joiningLeftSec ?? 0;
  if (s === -1) return null;
  if (s <= 0) return 0;
  const at = statusTime(g);
  const passed = at == null ? 0 : Math.max(0, Math.floor((now - at) / 1000));
  return Math.max(0, s - passed);
}

/** Open for the operator (Remote): what the cloud's open and close change. */
function remoteOpen(g: JoiningGateway, now: number): boolean {
  // A status without the window's kind is taken as the operator's.
  return joiningLeft(g, now) !== 0 && (g.joiningHow ?? 'remote') === 'remote';
}

/** A status after the request shows what it asked for. */
export function requestDone(g: JoiningGateway, req: JoinRequest, now: number): boolean {
  const at = statusTime(g);
  const fresh = at != null && at !== req.seen;
  return fresh && remoteOpen(g, now) === (req.kind === 'open');
}

export function joiningState(
  g: JoiningGateway,
  req: JoinRequest | undefined,
  now: number,
): JoinState {
  if (req && now - req.at < REQUEST_MAX_MS && !requestDone(g, req, now)) {
    return { kind: req.kind === 'open' ? 'opening' : 'closing', late: now - req.at >= CONFIRM_MS };
  }
  const left = joiningLeft(g, now);
  if (left === 0) return { kind: 'closed' };
  return { kind: 'open', how: g.joiningHow ?? 'remote', left };
}

/** The state in one line, for the gateway called `name`. */
export function joiningHeadline(s: JoinState, name: string): string {
  switch (s.kind) {
    case 'closed':
      return `Joining is closed at ${name}`;
    case 'opening':
      return s.late ? `${name} has not confirmed — is it online?` : `Opening joining at ${name}…`;
    case 'closing':
      return s.late
        ? `${name} has not confirmed the close — is it online?`
        : `Closing joining at ${name}…`;
    case 'open': {
      const left = s.left == null ? 'until closed' : `${clock(s.left)} left`;
      return s.how === 'local'
        ? `Open at ${name} by its button, for one node · ${left}`
        : `Joining is open at ${name} · ${left}`;
    }
  }
}

/** The operator can close it: open or being opened by the cloud, not the gateway's button. */
export function closable(s: JoinState): boolean {
  return s.kind === 'opening' || (s.kind === 'open' && s.how === 'remote');
}

/** Nodes can ask now, or will in a moment. */
export function joiningOpen(s: JoinState): boolean {
  return s.kind === 'open' || s.kind === 'opening';
}

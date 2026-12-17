// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { clock } from './format.js';
import {
  CONFIRM_MS,
  closable,
  type JoiningGateway,
  joiningHeadline,
  joiningLeft,
  joiningState,
  REQUEST_MAX_MS,
  requestDone,
} from './joining.js';

const T0 = Date.parse('2026-12-08T09:00:00Z');
const closed: JoiningGateway = { joiningLeftSec: 0, joiningHow: null, lastSeenAt: new Date(T0) };
const remote = (left: number, at = T0): JoiningGateway => ({
  joiningLeftSec: left,
  joiningHow: 'remote',
  lastSeenAt: new Date(at),
});

describe('the countdown, from the status that carried it', () => {
  it('counts down from the time of that status', () => {
    expect(joiningLeft(remote(581), T0 + 1_000)).toBe(580);
    expect(joiningLeft(remote(581), T0 + 60_500)).toBe(521);
  });

  it('stops at 0: the gateway closes it itself', () => {
    expect(joiningLeft(remote(30), T0 + 45_000)).toBe(0);
    expect(joiningState(remote(30), undefined, T0 + 45_000)).toEqual({ kind: 'closed' });
  });

  it('until closed, and closed', () => {
    expect(joiningLeft(remote(-1), T0 + 3_600_000)).toBeNull();
    expect(joiningLeft(closed, T0)).toBe(0);
  });

  it('a status stamped ahead of the browser’s clock does not add time', () => {
    expect(joiningLeft(remote(120), T0 - 5_000)).toBe(120);
  });

  it('as a clock: minutes and seconds, hours above an hour', () => {
    expect(clock(581)).toBe('9:41');
    expect(clock(59)).toBe('0:59');
    expect(clock(3723)).toBe('1:02:03');
  });
});

describe('the operator’s open, until the gateway confirms it', () => {
  const open = { kind: 'open' as const, at: T0 + 1_000, seen: T0 };

  it('opening until a status after the click shows it open', () => {
    expect(joiningState(closed, open, T0 + 2_000)).toEqual({ kind: 'opening', late: false });
    const confirmed = remote(900, T0 + 1_500);
    expect(requestDone(confirmed, open, T0 + 2_000)).toBe(true);
    expect(joiningState(confirmed, open, T0 + 2_000)).toEqual({
      kind: 'open',
      how: 'remote',
      left: 900,
    });
  });

  it('a status from before the click confirms nothing', () => {
    // Open already at the click (the same status): no word from the gateway yet.
    expect(requestDone(remote(300), open, T0 + 2_000)).toBe(false);
  });

  it('a heartbeat after the click that still shows it closed: still opening', () => {
    const heartbeat = { ...closed, lastSeenAt: new Date(T0 + 1_200) };
    expect(joiningState(heartbeat, open, T0 + 3_000).kind).toBe('opening');
  });

  it('no word within 10 s: late, the panel asks whether it is online', () => {
    expect(joiningState(closed, open, open.at + CONFIRM_MS)).toEqual({
      kind: 'opening',
      late: true,
    });
  });

  it('a request not confirmed for long is let go: the status as it is', () => {
    expect(joiningState(closed, open, open.at + REQUEST_MAX_MS)).toEqual({ kind: 'closed' });
  });

  it('its button window open is not the operator’s', () => {
    const local = { ...remote(70, T0 + 1_500), joiningHow: 'local' as const };
    expect(requestDone(local, open, T0 + 2_000)).toBe(false);
  });
});

describe('the operator’s close', () => {
  const close = { kind: 'close' as const, at: T0 + 1_000, seen: T0 };

  it('closing until a status shows the operator’s window shut', () => {
    expect(joiningState(remote(600), close, T0 + 2_000)).toEqual({ kind: 'closing', late: false });
    const shut = { ...closed, lastSeenAt: new Date(T0 + 1_500) };
    expect(joiningState(shut, close, T0 + 2_000)).toEqual({ kind: 'closed' });
  });

  it('the button window still open after the close: done, shown as the button’s', () => {
    const local = {
      joiningLeftSec: 50,
      joiningHow: 'local' as const,
      lastSeenAt: new Date(T0 + 1_500),
    };
    expect(requestDone(local, close, T0 + 2_000)).toBe(true);
    expect(joiningState(local, close, T0 + 2_000)).toMatchObject({ kind: 'open', how: 'local' });
  });
});

describe('the state in words', () => {
  it('each state', () => {
    const name = 'GW-Olimex';
    expect(joiningHeadline({ kind: 'closed' }, name)).toBe('Joining is closed at GW-Olimex');
    expect(joiningHeadline({ kind: 'opening', late: false }, name)).toBe(
      'Opening joining at GW-Olimex…',
    );
    expect(joiningHeadline({ kind: 'opening', late: true }, name)).toBe(
      'GW-Olimex has not confirmed — is it online?',
    );
    expect(joiningHeadline({ kind: 'open', how: 'remote', left: 581 }, name)).toBe(
      'Joining is open at GW-Olimex · 9:41 left',
    );
    expect(joiningHeadline({ kind: 'open', how: 'remote', left: null }, name)).toBe(
      'Joining is open at GW-Olimex · until closed',
    );
    expect(joiningHeadline({ kind: 'open', how: 'local', left: 72 }, name)).toBe(
      'Open at GW-Olimex by its button, for one node · 1:12 left',
    );
  });

  it('only the operator’s window can be closed from here', () => {
    expect(closable({ kind: 'open', how: 'remote', left: 10 })).toBe(true);
    expect(closable({ kind: 'opening', late: true })).toBe(true);
    expect(closable({ kind: 'open', how: 'local', left: 10 })).toBe(false);
    expect(closable({ kind: 'closed' })).toBe(false);
  });
});

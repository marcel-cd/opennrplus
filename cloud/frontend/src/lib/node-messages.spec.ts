// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { lastEventText, messageWayText } from './node-messages.js';

describe('the way of a node’s last message', () => {
  it('hops and delay as the gateway told them', () => {
    expect(messageWayText({ lastHopCount: 2, lastDelayMs: 643 })).toBe('2 hops, 643 ms');
    expect(messageWayText({ lastHopCount: 1, lastDelayMs: 0 })).toBe('1 hop, 0 ms');
    expect(messageWayText({ lastHopCount: 4, lastDelayMs: 1250 })).toBe('4 hops, 1.3 s');
  });

  it('only what is known', () => {
    expect(messageWayText({ lastHopCount: 3, lastDelayMs: null })).toBe('3 hops');
    expect(messageWayText({ lastHopCount: null, lastDelayMs: 80 })).toBe('80 ms');
  });

  it('nothing from a gateway that tells neither', () => {
    expect(messageWayText({ lastHopCount: null, lastDelayMs: null })).toBeNull();
  });
});

describe('a node’s last event', () => {
  const ts = new Date(Date.now() - 12_000);

  it('its kind and how long ago', () => {
    expect(lastEventText({ ts, kind: 'button', timeKnown: true })).toBe('button, 12 s ago');
  });

  it('its arrival, and that its own time is not known', () => {
    expect(lastEventText({ ts, kind: 'motion', timeKnown: false })).toBe(
      'motion, received 12 s ago (time of the event not known)',
    );
  });

  it('none yet', () => {
    expect(lastEventText(undefined)).toBe('—');
  });
});

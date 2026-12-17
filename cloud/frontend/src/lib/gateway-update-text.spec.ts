// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { GatewayUpdate } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { gatewayUpdateText, updateUnderWay } from './gateway-update-text.js';

const T0 = new Date('2026-12-16T12:00:00Z');
const MIN = 60_000;
const u = (over: Partial<GatewayUpdate> = {}): GatewayUpdate => ({
  state: 'receiving',
  version: 'v0.4.0',
  from: null,
  running: null,
  reason: null,
  at: T0,
  ...over,
});
const now = (ms: number) => T0.getTime() + ms;

describe("a gateway's last update in plain words", () => {
  it('none yet', () => {
    expect(gatewayUpdateText(null)).toBeNull();
  });

  it('under way, live; silent for 15 min, a warning', () => {
    expect(gatewayUpdateText(u(), now(MIN))).toEqual({ text: 'Receiving v0.4.0', tone: 'live' });
    expect(gatewayUpdateText(u({ state: 'trial', from: 'v0.3.0' }), now(MIN))?.text).toMatch(
      /Trying v0\.4\.0 \(was v0\.3\.0\)/,
    );
    expect(gatewayUpdateText(u({ state: 'stored' }), now(16 * MIN))).toEqual({
      text: 'v0.4.0 stored, then no word for 15 min',
      tone: 'warn',
    });
  });

  it('the end: updated, refused, rolled back, not sent', () => {
    expect(gatewayUpdateText(u({ state: 'good' }), now(MIN))).toEqual({
      text: 'Updated to v0.4.0',
      tone: 'ok',
    });
    expect(gatewayUpdateText(u({ state: 'refused', reason: 'busy' }), now(MIN))?.text).toBe(
      'Refused v0.4.0: another image was coming in',
    );
    expect(
      gatewayUpdateText(u({ state: 'rolled_back', reason: 'cloud', running: 'v0.3.0' }), now(MIN)),
    ).toEqual({ text: 'v0.4.0 failed, it did not reach the cloud: back on v0.3.0', tone: 'err' });
    expect(
      gatewayUpdateText(
        u({ state: 'rolled_back', reason: 'radio', running: 'v0.3.0', radio: 'upload: rc 3 at 0' }),
        now(MIN),
      )?.text,
    ).toBe(
      'v0.4.0 failed, its radio did not take the new radio image (upload: rc 3 at 0): back on v0.3.0',
    );
    expect(gatewayUpdateText(u({ state: 'refused', reason: 'new reason' }), now(MIN))?.text).toBe(
      'Refused v0.4.0: new reason',
    );
    expect(gatewayUpdateText(u({ state: 'not_sent', reason: 'too big' }), now(MIN))?.tone).toBe(
      'err',
    );
  });

  it('under way: what the cloud refuses a new update for', () => {
    expect(updateUnderWay(u({ state: 'sent' }), now(MIN))).toBe(true);
    expect(updateUnderWay(u({ state: 'trial' }), now(14 * MIN))).toBe(true);
    expect(updateUnderWay(u({ state: 'trial' }), now(15 * MIN))).toBe(false);
    expect(updateUnderWay(u({ state: 'good' }), now(MIN))).toBe(false);
    expect(updateUnderWay(null)).toBe(false);
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { DiagTell, LEASE_S, RENEW_MS } from './diag-tell.js';

// Both read the environment at import; these tests need neither.
vi.mock('../db/db.module.js', () => ({ DB: Symbol('DB') }));
vi.mock('../ingress/mqtt-publisher.service.js', () => ({ MqttPublisherService: class {} }));

function make() {
  const sent: { code: string; seconds: number; intervalS: number }[] = [];
  const publisher = {
    publishDiagCommand: (code: string, seconds: number, intervalS: number) =>
      sent.push({ code, seconds, intervalS }),
    publishDeviceCommand: vi.fn(),
  } as unknown as MqttPublisherService;
  return { tell: new DiagTell({} as Db, publisher), sent };
}

describe('DiagTell', () => {
  beforeEach(() => vi.useFakeTimers());
  afterEach(() => vi.useRealTimers());

  it('tells a gateway on for the lease, again when half of it is gone', () => {
    const { tell, sent } = make();
    tell.gatewayIfDue('g', 'GW-01', 30);
    expect(sent).toEqual([{ code: 'GW-01', seconds: LEASE_S, intervalS: 30 }]);
    vi.advanceTimersByTime(60_000);
    tell.heard('gw:g');
    tell.gatewayIfDue('g', 'GW-01', 30);
    expect(sent).toHaveLength(1);
    // still reporting, but the lease is half gone
    for (let t = 0; t < RENEW_MS; t += 30_000) {
      vi.advanceTimersByTime(30_000);
      tell.heard('gw:g');
    }
    tell.gatewayIfDue('g', 'GW-01', 30);
    expect(sent).toHaveLength(2);
  });

  it('tells a silent gateway again after two intervals and the slack', () => {
    const { tell, sent } = make();
    tell.gatewayIfDue('g', 'GW-01', 30);
    vi.advanceTimersByTime(80_000);
    tell.gatewayIfDue('g', 'GW-01', 30);
    expect(sent).toHaveLength(1);
    vi.advanceTimersByTime(20_000);
    tell.gatewayIfDue('g', 'GW-01', 30);
    expect(sent).toHaveLength(2);
  });

  it('tells one still reporting while off to stop, at most once a minute', () => {
    const { tell, sent } = make();
    tell.gateway('g', 'GW-01', false, 30);
    tell.gateway('g', 'GW-01', false, 30);
    expect(sent).toEqual([{ code: 'GW-01', seconds: 0, intervalS: 30 }]);
    vi.advanceTimersByTime(61_000);
    tell.gateway('g', 'GW-01', false, 30);
    expect(sent).toHaveLength(2);
  });
});

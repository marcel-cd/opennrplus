// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { gatewayEventText } from './gateway-event-text.js';

const boot = (detail: Record<string, unknown>) => gatewayEventText({ event: 'boot', detail });

describe("a gateway's event as the page's line", () => {
  it('a start after an update, a power-on, a restart', () => {
    expect(boot({ firmware: '0.5.2', reason: 'ota', reset: 'software' })).toBe(
      'started 0.5.2 after an update',
    );
    expect(boot({ firmware: '0.5.2', reason: 'poweron', reset: 'poweron' })).toBe(
      'switched on (0.5.2)',
    );
    expect(boot({ firmware: '0.5.2', reason: 'reset', reset: 'software' })).toBe(
      'restarted (0.5.2)',
    );
  });

  it('a crash says where; a watchdog and a dropped supply are named', () => {
    expect(
      boot({
        firmware: '0.5.2',
        reason: 'watchdog',
        reset: 'panic',
        crash: 'LoadProhibited at 0x4201abcd in tybus, from 0x42012345',
      }),
    ).toBe(
      'restarted after a crash (0.5.2): LoadProhibited at 0x4201abcd in tybus, from 0x42012345',
    );
    expect(boot({ firmware: '0.5.2', reason: 'watchdog', reset: 'panic' })).toBe(
      'restarted after a crash (0.5.2)',
    );
    expect(boot({ firmware: '0.5.2', reason: 'watchdog', reset: 'rtc watchdog' })).toBe(
      'restarted by its rtc watchdog (0.5.2)',
    );
    expect(boot({ firmware: '0.5.2', reason: 'poweron', reset: 'brownout' })).toBe(
      'restarted (0.5.2): its supply dropped',
    );
  });

  it('a crash after an update is still a crash', () => {
    expect(
      boot({ firmware: '0.5.2', reason: 'ota', reset: 'panic', crash: 'abort at 0x1' }),
    ).toMatch(/^restarted after a crash \(0\.5\.2\): abort at 0x1$/);
  });

  it('a new firmware that crashed on its trial, told by the old one', () => {
    expect(
      boot({
        firmware: '0.5.1',
        reason: 'watchdog',
        reset: 'panic',
        crash: 'abort at 0x1',
        crash_of: '0.5.2',
      }),
    ).toBe('back (0.5.1) after 0.5.2 crashed: abort at 0x1');
  });

  it('a firmware that does not say the cause', () => {
    expect(boot({ firmware: '0.5.1', reason: 'watchdog' })).toBe(
      'restarted after a crash or by a watchdog (0.5.1)',
    );
    expect(boot({ firmware: '0.5.1', reason: 'poweron' })).toBe('switched on (0.5.1)');
    expect(boot({})).toBe('restarted');
  });

  it('every other event by its name', () => {
    expect(gatewayEventText({ event: 'gateway_update', detail: {} })).toBe('gateway update');
  });
});

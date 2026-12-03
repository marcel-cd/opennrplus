// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { changeProblems, type NetworkSettingsView } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';

/** A network whose gateway reported a few keys (plan 4.10b). */
const view: NetworkSettingsView = {
  gateways: [{ code: 'GW-01', confName: 'dev', hostConfName: 'dev', reportedAt: null }],
  fixed: {
    mcs: 3,
    partLen: 4,
    door: 8,
    security: 1,
    rxMaxLen: 256,
    sduMax: 256,
    txBufs: 4,
    rxBufs: 4,
  },
  keys: [
    { name: 'radio.tx_power_dbm', initial: 10, value: 10, min: 0, max: 23, allowed: [] },
    { name: 'radio.channel', initial: 0, value: 1671, min: 0, max: 0x1fff, allowed: [] },
    {
      name: 'beacon.cluster_period_ms',
      initial: 2000,
      value: 2000,
      min: 10,
      max: 32000,
      allowed: [10, 50, 100, 500, 1000, 1500, 2000, 4000, 8000, 16000, 32000],
    },
    { name: 'airtime.battery.repetition', initial: 250, value: 250, min: 0, max: 255, allowed: [] },
  ],
  app: [{ name: 'report_interval_s', initial: 60, value: 60, min: 10, max: 86400, allowed: [] }],
  mismatch: [],
};

describe("a change against the gateways' settings", () => {
  it('takes keys they know, in their safe ranges and codes', () => {
    expect(
      changeProblems(view, {
        channel: 1665,
        reportIntervalS: 300,
        mac: {
          'radio.tx_power_dbm': 23,
          'beacon.cluster_period_ms': 1000,
          'airtime.battery.repetition': 100,
        },
      }),
    ).toEqual([]);
    // Back to the file's: always.
    expect(changeProblems(view, { channel: null, mac: { 'radio.tx_power_dbm': null } })).toEqual(
      [],
    );
  });

  it('refuses unknown keys, values out of range, values without a code', () => {
    const p = changeProblems(view, {
      reportIntervalS: 5,
      mac: {
        'radio.mcs': 3, // fixed since 4.10: no key
        'radio.tx_power_dbm': -5,
        'beacon.cluster_period_ms': 1234,
        'radio.channel': 1665, // the network's channel field
      },
    });
    expect(p).toHaveLength(5);
    expect(p.join('\n')).toMatch(/radio\.mcs: no key/);
    expect(p.join('\n')).toMatch(/radio\.tx_power_dbm: 0\.\.23/);
    expect(p.join('\n')).toMatch(/beacon\.cluster_period_ms: one of/);
    expect(p.join('\n')).toMatch(/report_interval_s: 10\.\.86400/);
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  AIRTIME_REPETITION,
  changeProblems,
  macApply,
  macEncodedSize,
  macKnown,
  type NetworkSettingsView,
  settingsOf,
} from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';

/** A network whose gateway reported a few settings (plan 4.10b, 4.5d-3a). */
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
  mac: {
    initial: {
      radio: { txPowerDbm: 10, channel: 0 },
      beacon: { clusterPeriodMs: 2000 },
      airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 250 }],
    },
    value: {
      radio: { txPowerDbm: 10, channel: 1671 },
      beacon: { clusterPeriodMs: 2000 },
      airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 250 }],
    },
    min: {
      radio: { txPowerDbm: 0, channel: 0 },
      beacon: { clusterPeriodMs: 10 },
      airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 0 }],
    },
    max: {
      radio: { txPowerDbm: 23, channel: 0x1fff },
      beacon: { clusterPeriodMs: 32000 },
      airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 255 }],
    },
    coded: { beacon: { clusterPeriodMs: [10, 50, 100, 500, 1000, 1500, 2000, 4000, 8000] } },
  },
  app: {
    initial: { reportIntervalS: 60, diagIntervalS: 30 },
    value: { reportIntervalS: 60, diagIntervalS: 30 },
    min: { reportIntervalS: 10, diagIntervalS: 10 },
    max: { reportIntervalS: 86400, diagIntervalS: 3600 },
  },
  nodeMacConfigMax: 160,
  mismatch: [],
};

describe("the gateways' settings", () => {
  it('are rows by field, in the protobuf order, the codes with theirs', () => {
    const rows = settingsOf(view);
    expect(rows).toHaveLength(6);
    expect(rows[0]).toEqual({
      ref: { kind: 'mac', group: 'radio', field: 'txPowerDbm' },
      initial: 10,
      value: 10,
      min: 0,
      max: 23,
      allowed: [],
    });
    expect(rows[2]?.allowed).toContain(2000);
    expect(rows[3]?.ref).toEqual({ kind: 'airtime', profile: 1, field: AIRTIME_REPETITION });
    expect(rows[5]?.ref).toEqual({ kind: 'app', field: 'diagIntervalS' });
  });
});

describe("a change against the gateways' settings", () => {
  it('takes fields they have, in their safe ranges and codes', () => {
    expect(
      changeProblems(view, {
        channel: 1665,
        reportIntervalS: 300,
        mac: { radio: { txPowerDbm: 23 }, beacon: { clusterPeriodMs: 1000 } },
        airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 100 }],
      }),
    ).toEqual([]);
    // Back to the file's: always.
    expect(changeProblems(view, { channel: null, mac: { radio: { txPowerDbm: null } } })).toEqual(
      [],
    );
  });

  it('refuses unknown fields, values out of range, values without a code', () => {
    const p = changeProblems(view, {
      reportIntervalS: 5,
      mac: {
        radio: { mcs: 3, txPowerDbm: -5, channel: 1665 }, // mcs: fixed since 4.10
        beacon: { clusterPeriodMs: 1234 },
      },
      airtime: [{ profile: 9, field: AIRTIME_REPETITION, value: 5 }],
    });
    expect(p).toHaveLength(6);
    const all = p.join('\n');
    expect(all).toMatch(/radio\.mcs: not a setting/);
    expect(all).toMatch(/radio\.tx_power_dbm: 0\.\.23/);
    expect(all).toMatch(/radio\.channel: set the network's channel/);
    expect(all).toMatch(/beacon\.cluster_period_ms: one of/);
    expect(all).toMatch(/airtime profile 9, field 1: not a setting/);
    expect(all).toMatch(/report_interval_s: 10\.\.86400/);
  });
});

describe('the stored MacConfig', () => {
  it('has its size on the wire, what a node update must carry (4.5d-3c)', () => {
    expect(macEncodedSize({}, 0)).toBe(2); // the version alone: optional, so sent
    // version 31 (2) + beacon {cluster_period_ms 1000} (2 + 3)
    expect(macEncodedSize({ beacon: { clusterPeriodMs: 1000 } }, 31)).toBe(7);
  });

  it('takes a change field by field; null goes back to the file', () => {
    const c = macApply(
      { beacon: { clusterPeriodMs: 500 }, airtime: [{ profile: 1, field: 1, value: 50 }] },
      { beacon: { clusterPeriodMs: null }, join: { windowS: 60 } },
      [
        { profile: 1, field: 1, value: null },
        { profile: 2, field: 2, value: 3 },
      ],
    );
    expect(c).toEqual({ join: { windowS: 60 }, airtime: [{ profile: 2, field: 2, value: 3 }] });
  });

  it('keeps only what the gateways have', () => {
    const c = macKnown(
      {
        radio: { txPowerDbm: 5 },
        harq: { maxRetx: 2 },
        airtime: [
          { profile: 1, field: 1, value: 9 },
          { profile: 7, field: 1, value: 9 },
        ],
      },
      view.mac?.max ?? null,
    );
    expect(c).toEqual({ radio: { txPowerDbm: 5 }, airtime: [{ profile: 1, field: 1, value: 9 }] });
  });
});

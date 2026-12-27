// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  AIRTIME_REPETITION,
  changeProblems,
  type GatewaySettingsReport,
  type MacConfig,
  macApply,
  macEncodedSize,
  macKnown,
  type NetworkConfigChange,
  type NetworkSettingsView,
  settingsOf,
} from '@opennrplus/shared';
import { describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import { SettingsService } from './settings.service.js';

// It reads the environment at import; the tests need no database.
vi.mock('../db/db.module.js', () => ({ DB: Symbol('DB') }));

/** A network whose gateway reported a few settings. */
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
      beacon: { clusterPeriodMs: 50 },
      airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 0 }],
    },
    max: {
      radio: { txPowerDbm: 23, channel: 0x1fff },
      beacon: { clusterPeriodMs: 32000 },
      airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 255 }],
    },
    coded: { beacon: { clusterPeriodMs: [50, 100, 500, 1000, 1500, 2000, 4000, 8000] } },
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
      changeProblems(
        view,
        {
          channel: 1665,
          reportIntervalS: 300,
          mac: { radio: { txPowerDbm: 23 }, beacon: { clusterPeriodMs: 1000 } },
          airtime: [{ profile: 1, field: AIRTIME_REPETITION, value: 100 }],
        },
        {},
      ),
    ).toEqual([]);
    // Back to the file's: always.
    expect(
      changeProblems(view, { channel: null, mac: { radio: { txPowerDbm: null } } }, {}),
    ).toEqual([]);
  });

  it('refuses unknown fields, values out of range, values without a code', () => {
    const p = changeProblems(
      view,
      {
        reportIntervalS: 5,
        mac: {
          radio: { mcs: 3, txPowerDbm: -5, channel: 1665 }, // mcs: fixed (C2)
          beacon: { clusterPeriodMs: 1234 },
        },
        airtime: [{ profile: 9, field: AIRTIME_REPETITION, value: 5 }],
      },
      {},
    );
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

describe('two settings that do not go together', () => {
  // Gateways that take a door period from 3 frames on. `file`: their
  // settings file's values; `running`: what they report as in use (the
  // file's unless said).
  const net = (file: MacConfig, running: MacConfig = file): NetworkSettingsView => ({
    ...view,
    mac: {
      initial: file,
      value: running,
      min: { mesh: { routersPerParent: 0 }, rach: { everyFrames: 3 } },
      max: { mesh: { routersPerParent: 8 }, rach: { everyFrames: 255 } },
      coded: {},
    },
  });
  const pair = (routersPerParent: number, everyFrames: number): MacConfig => ({
    mesh: { routersPerParent },
    rach: { everyFrames },
  });
  // A network with routers, its door every 10 frames.
  const mesh = net(pair(2, 10));
  const door = /rach\.every_frames: a multiple of 5 while mesh\.routers_per_parent is above 0/;

  it('refuses a door period off the 5-frame grid where nodes route', () => {
    for (const everyFrames of [3, 4, 8, 12, 254]) {
      const p = changeProblems(mesh, { mac: { rach: { everyFrames } } }, {});
      expect(p).toHaveLength(1);
      expect(p[0]).toMatch(door);
    }
    for (const everyFrames of [5, 10, 15, 100, 255]) {
      expect(changeProblems(mesh, { mac: { rach: { everyFrames } } }, {})).toEqual([]);
    }
    // 1 and 2: out of the range the gateways report, whatever the routers.
    expect(changeProblems(mesh, { mac: { rach: { everyFrames: 2 } } }, {}).join()).toMatch(
      /rach\.every_frames: 3\.\.255/,
    );
  });

  it('takes such a period without routers, and refuses routers with it', () => {
    expect(
      changeProblems(
        mesh,
        { mac: { rach: { everyFrames: 4 }, mesh: { routersPerParent: 0 } } },
        {},
      ),
    ).toEqual([]);
    // The operator stored that pair: no routers, the door every 4 frames.
    const star = pair(0, 4);
    expect(changeProblems(mesh, { mac: { mesh: { routersPerParent: 1 } } }, star)[0]).toMatch(door);
    // Back to the file's 10 frames: fits again.
    expect(
      changeProblems(
        mesh,
        { mac: { mesh: { routersPerParent: 1 }, rach: { everyFrames: null } } },
        star,
      ),
    ).toEqual([]);
    // Back to the file's routers with the stored 4 frames: does not fit.
    expect(changeProblems(mesh, { mac: { mesh: { routersPerParent: null } } }, star)[0]).toMatch(
      door,
    );
  });

  it('goes by what is stored, not by what a gateway reports as running', () => {
    // The file has no routers, the operator stored 2. The first gateway's
    // report is from before that (it is offline, or its new report is not
    // here yet) and still says 0.
    const old = net(pair(0, 10));
    const routers = { mesh: { routersPerParent: 2 } };
    expect(changeProblems(old, { mac: { rach: { everyFrames: 8 } } }, routers)[0]).toMatch(door);
    expect(changeProblems(old, { mac: { rach: { everyFrames: 15 } } }, routers)).toEqual([]);
    // The other way round: the operator stored 0 routers, the report still
    // says the file's 2. A door every 4 frames is taken.
    const none = { mesh: { routersPerParent: 0 } };
    expect(changeProblems(mesh, { mac: { rach: { everyFrames: 4 } } }, none)).toEqual([]);
    // Nothing stored any more (the operator went back to the file's 0
    // routers), the report still says 2: taken as well.
    const before = net(pair(0, 10), pair(2, 10));
    expect(changeProblems(before, { mac: { rach: { everyFrames: 4 } } }, {})).toEqual([]);
  });

  it('is checked by the backend with the stored configuration', async () => {
    // The database with one gateway's report: no routers in its file.
    const report: GatewaySettingsReport = {
      confName: 'dev',
      hostConfName: 'dev',
      fixed: view.fixed,
      mac: net(pair(0, 10)).mac,
      app: view.app,
      nodeMacConfigMax: 160,
    };
    const rows = [{ code: 'GW-01', settings: report, at: null }];
    const db = {
      select: () => ({ from: () => ({ where: () => ({ orderBy: async () => rows }) }) }),
    };
    const settings = new SettingsService(db as unknown as Db);
    const change = { mac: { rach: { everyFrames: 8 } } };
    await expect(settings.check(change, { mesh: { routersPerParent: 2 } }, 1)).rejects.toThrow(
      door,
    );
    await expect(settings.check(change, {}, 1)).resolves.toBeUndefined();
  });

  describe('a pair stored before the rule was checked', () => {
    // Routers and a door every 8 frames. The gateways refuse it and run
    // on their file's 2 and 10, which is what they report as running.
    const stored = pair(2, 8);
    const refusing = mesh;

    it('is not sent on with a change that leaves it wrong', () => {
      expect(
        changeProblems(refusing, { mac: { mesh: { routersPerParent: 3 } } }, stored)[0],
      ).toMatch(door);
      expect(changeProblems(refusing, { mac: { rach: { everyFrames: 12 } } }, stored)[0]).toMatch(
        door,
      );
    });

    it('is repaired by one change of either field', () => {
      const repairs: NetworkConfigChange[] = [
        { mac: { rach: { everyFrames: 10 } } },
        { mac: { rach: { everyFrames: null } } }, // the file's 10
        { mac: { mesh: { routersPerParent: 0 } } },
      ];
      for (const change of repairs) {
        expect(changeProblems(refusing, change, stored)).toEqual([]);
      }
    });

    it('holds up no change of another setting', () => {
      expect(changeProblems(refusing, { reportIntervalS: 300 }, stored)).toEqual([]);
    });
  });
});

describe('the stored MacConfig', () => {
  it('has its size on the wire, what a node update must carry', () => {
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

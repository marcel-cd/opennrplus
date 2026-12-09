// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { type MacConfig, NetworkConfigChange, NetworkParamsImport } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';
import { newJoinKey } from '../gateways/join-network.js';
import { buildNetworkConfig } from './network-config.build.js';

const params = {
  rowId: '7a1e59c6-a5ee-41f5-a950-cd6678471596',
  networkId: 0xb65f445c,
  macIntegrityKey: new Uint8Array(16).fill(0x11),
  macCipherKey: new Uint8Array(16).fill(0x22),
  keyIndex: 0,
  other: null,
};
const config = {
  networkId: 0xb65f445c,
  version: 7,
  channel: 1665,
  // harq.max_retx: a field these gateways do not report (another
  // firmware generation): not sent.
  mac: {
    radio: { txPowerDbm: 14 },
    harq: { maxRetx: 3 },
    beacon: { clusterPeriodMs: 1000 },
    airtime: [
      { profile: 2, field: 1, value: 40 },
      { profile: 1, field: 2, value: 3 },
    ],
  } as MacConfig,
  // Its own version: a key phase or a channel change leaves it (plan 4.5d-3c).
  macVersion: 5,
  reportIntervalS: 60,
  joinKeyFingerprint: null,
  keyIndex: 0,
  rekey: null,
};

describe('NetworkConfig for a gateway', () => {
  it('carries the network, its Long RD ID and the MacConfig set, numbered', () => {
    // What the gateways report (plan 4.10b): no harq group.
    const known: MacConfig = {
      radio: { txPowerDbm: 23 },
      beacon: { clusterPeriodMs: 32000 },
      airtime: [
        { profile: 1, field: 2, value: 255 },
        { profile: 2, field: 1, value: 255 },
      ],
    };
    const c = buildNetworkConfig(params, config, 1, new Date(1_796_000_000_000), undefined, known);
    const bytes = onrp.cloud.DownlinkEnvelope.encode({ networkConfig: c }).finish();
    const back = onrp.cloud.DownlinkEnvelope.decode(bytes).networkConfig!;
    expect(back.version).toBe(7);
    expect(back.networkId).toBe(0xb65f445c);
    expect(back.sinkLongRdId).toBe(1);
    expect(back.channel).toBe(1665);
    expect(Buffer.from(back.macIntegrityKey!).toString('hex')).toBe('11'.repeat(16));
    expect(Buffer.from(back.macCipherKey!).toString('hex')).toBe('22'.repeat(16));
    const mac = back.macConfig!;
    expect(mac.version).toBe(5);
    expect(mac.radio?.txPowerDbm).toBe(14);
    expect(mac.beacon?.clusterPeriodMs).toBe(1000);
    expect(onrp.cfg.Radio.toObject(mac.radio as onrp.cfg.Radio)).toEqual({ txPowerDbm: 14 });
    // The airtime by profile number, sorted: the same bytes for the same configuration.
    expect(mac.airtime?.map((a) => [a.profile, a.field, a.value])).toEqual([
      [1, 2, 3],
      [2, 1, 40],
    ]);
    // the nodes' report interval for the Join Response (C1, plan 5.3)
    expect(back.reportIntervalS).toBe(60);
  });

  it("leaves channel and report interval to the gateway's settings file when unset", () => {
    const c = buildNetworkConfig(
      params,
      { ...config, channel: null, reportIntervalS: null },
      1,
      new Date(),
    );
    const back = onrp.cloud.NetworkConfig.decode(onrp.cloud.NetworkConfig.encode(c).finish());
    expect(back.channel ?? null).toBeNull();
    expect(back.reportIntervalS).toBe(0);
    // Without a gateway's report (null): everything stored.
    expect(back.macConfig?.harq?.maxRetx).toBe(3);
    // Channel 0 set by the operator: the radio scans (sent, not absent).
    const scan = buildNetworkConfig(params, { ...config, channel: 0 }, 1, new Date());
    const b2 = onrp.cloud.NetworkConfig.decode(onrp.cloud.NetworkConfig.encode(scan).finish());
    expect(b2.channel).toBe(0);
  });

  it("carries the join servers' part: the join key and the block (3.4c)", () => {
    const joinKey = newJoinKey();
    const c = buildNetworkConfig(params, config, 1, new Date(), { joinKey, block: 1 });
    const back = onrp.cloud.NetworkConfig.decode(onrp.cloud.NetworkConfig.encode(c).finish());
    expect(Buffer.from(back.joinKey!).equals(joinKey)).toBe(true);
    expect(back.longRdFirst).toBe(0x0100);
    expect(back.longRdLast).toBe(0x01ff);
    // Without one: an empty key and no block, the gateway keeps its own.
    const none = onrp.cloud.NetworkConfig.decode(
      onrp.cloud.NetworkConfig.encode(buildNetworkConfig(params, config, 1, new Date())).finish(),
    );
    expect(none.joinKey!.length).toBe(0);
    expect(none.longRdFirst ?? 0).toBe(0);
  });

  it('carries the Key Index and the second pair of a rekey (5.5)', () => {
    const other = {
      index: 2,
      integrity: new Uint8Array(16).fill(0x33),
      cipher: new Uint8Array(16).fill(0x44),
    };
    const c = buildNetworkConfig({ ...params, keyIndex: 1, other }, config, 1, new Date());
    const back = onrp.cloud.NetworkConfig.decode(onrp.cloud.NetworkConfig.encode(c).finish());
    expect(back.keyIndex).toBe(1);
    expect(back.otherKey!.index).toBe(2);
    expect(Buffer.from(back.otherKey!.integrityKey!).toString('hex')).toBe('33'.repeat(16));
    expect(Buffer.from(back.otherKey!.cipherKey!).toString('hex')).toBe('44'.repeat(16));
    // Without a rekey: no second pair.
    const none = onrp.cloud.NetworkConfig.decode(
      onrp.cloud.NetworkConfig.encode(buildNetworkConfig(params, config, 1, new Date())).finish(),
    );
    expect(none.otherKey ?? null).toBeNull();
  });

  it('keeps negative values (sint32)', () => {
    const c = buildNetworkConfig(
      params,
      { ...config, mac: { radio: { txPowerDbm: -12 } } },
      1,
      new Date(),
    );
    const back = onrp.cloud.NetworkConfig.decode(onrp.cloud.NetworkConfig.encode(c).finish());
    expect(back.macConfig?.radio?.txPowerDbm).toBe(-12);
  });
});

describe('what the operator may change', () => {
  it('takes fields by group, null for the file, airtime by numbers, a channel', () => {
    expect(
      NetworkConfigChange.safeParse({
        channel: 1667,
        reportIntervalS: null,
        mac: { beacon: { clusterPeriodMs: 1000 }, radio: { txPowerDbm: null } },
        // An airtime profile's field by its numbers (plan 4.7, 4.5d-3a).
        airtime: [
          { profile: 4, field: 1, value: 20 },
          { profile: 0, field: 3, value: null },
        ],
      }).success,
    ).toBe(true);
  });

  it('refuses what is no structure (which fields exist: the settings, settings.spec.ts)', () => {
    const bad = [
      { mac: { 'beacon.cluster_period_ms': 1 } },
      { mac: { beacon: 1 } },
      { mac: { Beacon: { clusterPeriodMs: 1 } } },
      { mac: { beacon: { cluster_period_ms: 1 } } },
      { airtime: [{ profile: 'battery', field: 1, value: 1 }] },
      { airtime: [{ profile: 1, field: 4, value: 1 }] },
      { colour: 'red' },
    ];
    for (const b of bad) {
      expect(NetworkConfigChange.safeParse(b).success, JSON.stringify(b)).toBe(false);
    }
  });

  it('checks an import of the Network ID and keys', () => {
    const k = '00112233445566778899aabbccddeeff';
    expect(
      NetworkParamsImport.safeParse({ networkId: 0x00dece01, macIntegrityKey: k, macCipherKey: k })
        .success,
    ).toBe(true);
    expect(
      NetworkParamsImport.safeParse({ networkId: 0x00dece00, macIntegrityKey: k, macCipherKey: k })
        .success,
    ).toBe(false);
    expect(
      NetworkParamsImport.safeParse({ networkId: 0x01, macIntegrityKey: k, macCipherKey: k })
        .success,
    ).toBe(false);
    expect(
      NetworkParamsImport.safeParse({
        networkId: 0x00dece01,
        macIntegrityKey: 'abc',
        macCipherKey: k,
      }).success,
    ).toBe(false);
  });
});

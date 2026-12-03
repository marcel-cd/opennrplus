// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { NetworkConfigChange, NetworkParamsImport } from '@opennrplus/shared';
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
  // radio.mcs: stored before plan 4.10 made it fixed, not sent.
  mac: { 'radio.tx_power_dbm': 14, 'beacon.cluster_period_ms': 1000, 'radio.mcs': 3 },
  reportIntervalS: 60,
  joinKeyFingerprint: null,
  keyIndex: 0,
  rekey: null,
};

describe('NetworkConfig for a gateway', () => {
  it('carries the network, its Long RD ID and the MAC keys set, sorted', () => {
    // The keys the gateways report (plan 4.10b): radio.mcs no more.
    const known = new Set(['radio.tx_power_dbm', 'beacon.cluster_period_ms']);
    const c = buildNetworkConfig(params, config, 1, new Date(1_796_000_000_000), undefined, known);
    const bytes = onrp.cloud.DownlinkEnvelope.encode({ networkConfig: c }).finish();
    const back = onrp.cloud.DownlinkEnvelope.decode(bytes).networkConfig!;
    expect(back.version).toBe(7);
    expect(back.networkId).toBe(0xb65f445c);
    expect(back.sinkLongRdId).toBe(1);
    expect(back.channel).toBe(1665);
    expect(Buffer.from(back.macIntegrityKey!).toString('hex')).toBe('11'.repeat(16));
    expect(Buffer.from(back.macCipherKey!).toString('hex')).toBe('22'.repeat(16));
    expect(back.mac!.map((m) => [m.key, m.value])).toEqual([
      ['beacon.cluster_period_ms', 1000],
      ['radio.tx_power_dbm', 14],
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
    // Without a gateway's report (null): every key stored.
    expect(back.mac!.length).toBe(3);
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
      { ...config, mac: { 'radio.tx_power_dbm': -12 } },
      1,
      new Date(),
    );
    const back = onrp.cloud.NetworkConfig.decode(onrp.cloud.NetworkConfig.encode(c).finish());
    expect(back.mac![0]!.value).toBe(-12);
  });
});

describe('what the operator may change', () => {
  it('takes key names, null for the file, a channel', () => {
    expect(
      NetworkConfigChange.safeParse({
        channel: 1667,
        reportIntervalS: null,
        mac: {
          'beacon.cluster_period_ms': 1000,
          'radio.tx_power_dbm': null,
          // An airtime policy's field, of any policy (plan 4.7).
          'airtime.sensor.repetition': 20,
          'airtime.default.always_listen': 1,
        },
      }).success,
    ).toBe(true);
  });

  it('refuses what is no key name (which keys exist: the settings, settings.spec.ts)', () => {
    for (const key of ['version', 'nodot', 'Upper.case', 'a.b.c.d', '.x', 'x.', 'beacon.Period']) {
      expect(NetworkConfigChange.safeParse({ mac: { [key]: 1 } }).success, key).toBe(false);
    }
    expect(NetworkConfigChange.safeParse({ colour: 'red' }).success).toBe(false);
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

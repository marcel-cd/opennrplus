// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createECDH } from 'node:crypto';
import { type MacConfig, NetworkConfigChange } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';
import type { NetworkConfigRow } from '../gateways/network.service.js';
import { buildNetworkConfig, type NetworkPart, roleOf } from './network-config.build.js';

/** A join key as a gateway makes one (the cloud makes none). */
function joinKey(): Buffer {
  const ecdh = createECDH('prime256v1');
  ecdh.generateKeys();
  return ecdh.getPrivateKey();
}

const params = {
  rowId: '7a1e59c6-a5ee-41f5-a950-cd6678471596',
  networkId: 0xb65f445c,
  macIntegrityKey: new Uint8Array(16).fill(0x11),
  macCipherKey: new Uint8Array(16).fill(0x22),
  keyIndex: 0,
  other: null,
  joinKey: joinKey(),
  // The owner's own: what a new board of it takes over.
  sinkLongRdId: 1,
  range: { first: 0x0100, last: 0x01ff },
};
const OWNER = '6a480a9b-986a-4213-b63d-c95fadb0957b';
const config: NetworkConfigRow = {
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
  // Its own version: a key phase or a channel change leaves it.
  macVersion: 5,
  reportIntervalS: 60,
  joinKeyFingerprint: null,
  keyIndex: 0,
  rekey: null,
  ownerGatewayId: OWNER,
  restoring: false,
  rekeyRequests: 4,
  stateAt: null,
  nodes: 3,
  settingsVersion: null,
};
/** A follower's place: its own sink and block from the cloud. */
const follower: NetworkPart = { params, sinkLongRdId: 2, range: { first: 0x0200, last: 0x02ff } };
const Role = onrp.cloud.NetworkConfig.Role;

function wire(c: onrp.cloud.INetworkConfig | null): onrp.cloud.NetworkConfig {
  if (!c) throw new Error('no NetworkConfig');
  const bytes = onrp.cloud.DownlinkEnvelope.encode({ networkConfig: c }).finish();
  return onrp.cloud.DownlinkEnvelope.decode(bytes).networkConfig as onrp.cloud.NetworkConfig;
}

describe('the role of a gateway in the network (J3)', () => {
  it('the owner, its new board while it restores, every other one a follower', () => {
    expect(roleOf(OWNER, config, true)).toBe('owner');
    expect(roleOf(OWNER, { ...config, restoring: true }, true)).toBe('restore');
    // Nothing the owner reported: the new board runs its own.
    expect(roleOf(OWNER, { ...config, restoring: true }, false)).toBe('owner');
    expect(roleOf('another', config, true)).toBe('follower');
    expect(roleOf('another', { ...config, ownerGatewayId: null }, true)).toBe('follower');
  });
});

describe('NetworkConfig for a gateway', () => {
  it('to the owner: the settings and the key requests, no network', () => {
    const back = wire(buildNetworkConfig('owner', config, new Date(), follower));
    expect(back.role).toBe(Role.OWNER);
    expect(back.version).toBe(7);
    expect(back.channel).toBe(1665);
    expect(back.reportIntervalS).toBe(60);
    expect(back.macConfig?.version).toBe(5);
    expect(back.rekeyRequests).toBe(4);
    // It runs its own network: none of the network's fields.
    expect(back.networkId).toBe(0);
    expect(back.macIntegrityKey?.length ?? 0).toBe(0);
    expect(back.macCipherKey?.length ?? 0).toBe(0);
    expect(back.sinkLongRdId).toBe(0);
    expect(back.joinKey?.length ?? 0).toBe(0);
    expect(back.longRdFirst ?? 0).toBe(0);
    expect(back.otherKey ?? null).toBeNull();
    // No followers: the counts stay out.
    expect(back.followers ?? 0).toBe(0);
  });

  it('to the owner: how many follow it and how many are away (K2)', () => {
    const back = wire(
      buildNetworkConfig('owner', config, new Date(), null, null, { count: 2, away: 1 }),
    );
    expect(back.followers).toBe(2);
    expect(back.followersAway).toBe(1);
    // Not to a follower: it starts no key change.
    const f = wire(
      buildNetworkConfig('follower', config, new Date(), follower, null, { count: 2, away: 1 }),
    );
    expect(f.followers ?? 0).toBe(0);
  });

  it("to a follower and a new board: the owner's settings version, not the cloud's count (C2)", () => {
    const withState = { ...config, settingsVersion: 9 };
    expect(
      wire(buildNetworkConfig('follower', withState, new Date(), follower)).macConfig?.version,
    ).toBe(9);
    expect(
      wire(buildNetworkConfig('restore', withState, new Date(), follower)).macConfig?.version,
    ).toBe(9);
  });

  it('to a follower: the network, its own Long RD ID and block, the MacConfig set', () => {
    // What the gateways report: no harq group.
    const known: MacConfig = {
      radio: { txPowerDbm: 23 },
      beacon: { clusterPeriodMs: 32000 },
      airtime: [
        { profile: 1, field: 2, value: 255 },
        { profile: 2, field: 1, value: 255 },
      ],
    };
    const now = new Date(1_796_000_000_000);
    const back = wire(buildNetworkConfig('follower', config, now, follower, known));
    expect(back.role).toBe(Role.FOLLOWER);
    expect(back.version).toBe(7);
    expect(back.networkId).toBe(0xb65f445c);
    expect(back.sinkLongRdId).toBe(2);
    expect(back.channel).toBe(1665);
    expect(Buffer.from(back.macIntegrityKey!).toString('hex')).toBe('11'.repeat(16));
    expect(Buffer.from(back.macCipherKey!).toString('hex')).toBe('22'.repeat(16));
    expect(Buffer.from(back.joinKey!).equals(params.joinKey)).toBe(true);
    expect([back.longRdFirst, back.longRdLast]).toEqual([0x0200, 0x02ff]);
    // A follower starts no key change.
    expect(back.rekeyRequests).toBe(0);
    const mac = back.macConfig!;
    expect(mac.version).toBe(5);
    expect(onrp.cfg.Radio.toObject(mac.radio as onrp.cfg.Radio)).toEqual({ txPowerDbm: 14 });
    expect(mac.beacon?.clusterPeriodMs).toBe(1000);
    expect(mac.harq ?? null).toBeNull();
    // The airtime by profile number, sorted: the same bytes for the same configuration.
    expect(mac.airtime?.map((a) => [a.profile, a.field, a.value])).toEqual([
      [1, 2, 3],
      [2, 1, 40],
    ]);
  });

  it("to a new board of the owner: the owner's network, sink and block, to run as its own", () => {
    const restore = { params, sinkLongRdId: 1, range: params.range };
    const back = wire(buildNetworkConfig('restore', config, new Date(), restore));
    expect(back.role).toBe(Role.RESTORE);
    expect(back.networkId).toBe(0xb65f445c);
    expect(back.sinkLongRdId).toBe(1);
    expect([back.longRdFirst, back.longRdLast]).toEqual([0x0100, 0x01ff]);
    expect(Buffer.from(back.joinKey!).equals(params.joinKey)).toBe(true);
    // The requests so far, to take as counted.
    expect(back.rekeyRequests).toBe(4);
  });

  it('nothing to a follower or a new board while the owner reported no network', () => {
    expect(buildNetworkConfig('follower', config, new Date(), null)).toBeNull();
    expect(buildNetworkConfig('restore', config, new Date(), null)).toBeNull();
    expect(buildNetworkConfig('owner', config, new Date(), null)).not.toBeNull();
  });

  it("leaves channel and report interval to the gateway's settings file when unset", () => {
    const unset = { ...config, channel: null, reportIntervalS: null };
    const back = wire(buildNetworkConfig('owner', unset, new Date(), null));
    expect(back.channel ?? null).toBeNull();
    expect(back.reportIntervalS).toBe(0);
    // Without a gateway's report (null): everything stored.
    expect(back.macConfig?.harq?.maxRetx).toBe(3);
    // Channel 0 set by the operator: the radio scans (sent, not absent).
    const scan = wire(buildNetworkConfig('owner', { ...config, channel: 0 }, new Date(), null));
    expect(scan.channel).toBe(0);
  });

  it('carries the Key Index and the second pair of a key change to a follower (K2)', () => {
    const other = {
      index: 2,
      integrity: new Uint8Array(16).fill(0x33),
      cipher: new Uint8Array(16).fill(0x44),
    };
    const changing = { ...follower, params: { ...params, keyIndex: 1, other } };
    const back = wire(buildNetworkConfig('follower', config, new Date(), changing));
    expect(back.keyIndex).toBe(1);
    expect(back.otherKey!.index).toBe(2);
    expect(Buffer.from(back.otherKey!.integrityKey!).toString('hex')).toBe('33'.repeat(16));
    expect(Buffer.from(back.otherKey!.cipherKey!).toString('hex')).toBe('44'.repeat(16));
    // Without a key change: no second pair.
    const none = wire(buildNetworkConfig('follower', config, new Date(), follower));
    expect(none.otherKey ?? null).toBeNull();
  });

  it('keeps negative values (sint32)', () => {
    const neg = { ...config, mac: { radio: { txPowerDbm: -12 } } };
    const back = wire(buildNetworkConfig('owner', neg, new Date(), null));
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
        // An airtime profile's field by its numbers.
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
});

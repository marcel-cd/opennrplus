// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createECDH, randomBytes } from 'node:crypto';
import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it } from 'vitest';
import type { Db } from '../db/client.js';
import type { NetworkRow } from '../db/schema/network.js';
import { joinKeyFingerprint } from '../gateways/join-network.js';
import { buildNetworkConfig } from '../network/network-config.build.js';
import { openNetwork, sealNetwork, unopenedNetwork } from './network-secrets.js';
import { SecretBox } from './secret-box.js';

// NetworkService loads config/env.ts (through the DB module), which exits on
// missing settings: set them, then load it.
let Network: typeof import('../gateways/network.service.js');
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  Network = await import('../gateways/network.service.js');
});

const box = new SecretBox(randomBytes(32));
const ROW_ID = '7a1e59c6-a5ee-41f5-a950-cd6678471596';
const OWNER = '6a480a9b-986a-4213-b63d-c95fadb0957b';

function joinKey(): Buffer {
  const ecdh = createECDH('prime256v1');
  ecdh.generateKeys();
  return ecdh.getPrivateKey();
}

/** What the owner reported: a key change handing out the next pair. */
const plain = {
  macIntegrityKey: Buffer.alloc(16, 0x11),
  macCipherKey: Buffer.alloc(16, 0x22),
  otherIntegrityKey: Buffer.alloc(16, 0x44),
  otherCipherKey: Buffer.alloc(16, 0x55),
  joinKey: joinKey(),
};

/** The network row as written before the secrets were encrypted (version 0). */
const before = {
  id: ROW_ID,
  singleton: 1,
  ownerGatewayId: OWNER,
  ownerRestoring: false,
  networkId: 0xb65f445c,
  keyIndex: 1,
  otherKeyIndex: 2,
  rekeyPhase: 'handing_out',
  rekeyPhaseAt: new Date(),
  rekeyReason: 'node removed',
  rekeyRequests: 0,
  sinkLongRdId: 1,
  longRdFirst: 0x0100,
  longRdLast: 0x01ff,
  settingsVersion: 3,
  nodes: 4,
  stateAt: new Date(),
  nextLongRdId: 3,
  configVersion: 7,
  macVersion: 5,
  channel: null,
  reportIntervalS: null,
  macConfig: {},
  diagOn: false,
  diagIntervalS: null,
  createdAt: new Date(),
  updatedAt: new Date(),
  secretsVersion: 0,
  ...plain,
} satisfies NetworkRow;

/** The same row as the database keeps it now. */
const sealed: NetworkRow = { ...before, ...sealNetwork(box, ROW_ID, plain) };

const same = (a: Uint8Array | null, b: Uint8Array) => a != null && Buffer.from(a).equals(b);

describe('the network row keeps its keys encrypted', () => {
  it('seals every key, bound to the row; opens them as the owner reported them', () => {
    expect(sealed.secretsVersion).toBe(1);
    for (const f of ['macIntegrityKey', 'macCipherKey', 'otherCipherKey', 'joinKey'] as const) {
      expect(same(sealed[f], plain[f])).toBe(false);
    }
    const opened = openNetwork(box, sealed);
    expect(same(opened.macIntegrityKey, plain.macIntegrityKey)).toBe(true);
    expect(same(opened.macCipherKey, plain.macCipherKey)).toBe(true);
    expect(same(opened.otherIntegrityKey, plain.otherIntegrityKey)).toBe(true);
    expect(same(opened.otherCipherKey, plain.otherCipherKey)).toBe(true);
    expect(same(opened.joinKey, plain.joinKey)).toBe(true);
    expect(unopenedNetwork(box, sealed)).toBe(0);
  });

  it('a row written before is read as it is; an empty one stays empty', () => {
    expect(openNetwork(box, before)).toBe(before);
    const none = { ...plain, otherIntegrityKey: null, otherCipherKey: null };
    const row = { ...before, ...sealNetwork(box, ROW_ID, none) };
    expect(openNetwork(box, row).otherIntegrityKey).toBeNull();
    expect(same(openNetwork(box, row).macCipherKey, plain.macCipherKey)).toBe(true);
  });

  it('under another key, or moved from another row, the keys read as missing', () => {
    const other = new SecretBox(randomBytes(32));
    expect(openNetwork(other, sealed).macIntegrityKey).toBeNull();
    expect(Network.toParams(openNetwork(other, sealed))).toBeNull();
    expect(unopenedNetwork(other, sealed)).toBe(5);
    const moved = { ...sealed, id: OWNER };
    expect(openNetwork(box, moved).joinKey).toBeNull();
  });

  it('seals only a change that has all of them', () => {
    const { joinKey: _left, ...some } = plain;
    expect(() => sealNetwork(box, ROW_ID, some)).toThrow(/joinKey/);
  });
});

describe('the network a follower gets, from the encrypted row', () => {
  it('NetworkService reads the row, the NetworkConfig carries the keys as reported', async () => {
    const db = {
      insert: () => ({ values: () => ({ onConflictDoNothing: async () => {} }) }),
      select: () => ({ from: () => ({ where: () => ({ limit: async () => [sealed] }) }) }),
    } as unknown as Db;
    const svc = new Network.NetworkService(db, box);
    const row = await svc.ensureRow();
    const config = Network.toConfig(row);
    expect(config.joinKeyFingerprint).toBe(joinKeyFingerprint(plain.joinKey));
    const params = Network.toParams(row);
    expect(params).not.toBeNull();
    const net = { params: params!, sinkLongRdId: 2, range: { first: 0x0200, last: 0x02ff } };
    const msg = buildNetworkConfig('follower', config, new Date(), net);
    const bytes = onrp.cloud.DownlinkEnvelope.encode({ networkConfig: msg }).finish();
    const back = onrp.cloud.DownlinkEnvelope.decode(bytes).networkConfig!;
    expect(back.networkId).toBe(0xb65f445c);
    expect(same(back.macIntegrityKey ?? null, plain.macIntegrityKey)).toBe(true);
    expect(same(back.macCipherKey ?? null, plain.macCipherKey)).toBe(true);
    expect(same(back.joinKey ?? null, plain.joinKey)).toBe(true);
    // The pair a key change hands out, under its Key Index.
    expect(await svc.read()).toMatchObject({ keyIndex: 1, other: { index: 2 } });
    expect(same((await svc.read())!.other!.cipher, plain.otherCipherKey)).toBe(true);
  });
});

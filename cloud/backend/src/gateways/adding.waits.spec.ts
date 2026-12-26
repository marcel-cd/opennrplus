// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A gateway with nodes of its own, added from the found list, waits for a
// yes at the gateway (rule G1): marked when it is added, no more once it is
// heard. The services as they are, the database a stub.

import { beforeAll, describe, expect, it } from 'vitest';
import { gateways } from '../db/schema/gateways.js';
import { placeOf, waitsAgain } from './adding.place.js';

// The services load `config/env.ts`, which exits the process on missing
// vars — set them, then load them.
let GatewaysService: typeof import('./gateways.service.js').GatewaysService;
let GatewayAddingService: typeof import('./adding.service.js').GatewayAddingService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ GatewaysService } = await import('./gateways.service.js'));
  ({ GatewayAddingService } = await import('./adding.service.js'));
});

type Row = Record<string, unknown>;

/** Selects answered in turn with `selects`; what is written to the gateways is kept. */
function stubDb(selects: Row[][]) {
  const written: Row[] = [];
  const rows = (r: Row[]) =>
    Object.assign(Promise.resolve(r), { limit: async () => r, returning: async () => r });
  const keep = (t: unknown, v: Row) => {
    if (t === gateways) written.push(v);
    return rows([{ id: 'a-gateway', lanAddress: null, ...v }]);
  };
  const db = {
    select: () => ({
      from: () => {
        const r = rows(selects.shift() ?? []);
        return Object.assign(r, { where: () => r });
      },
    }),
    insert: (t: unknown) => ({ values: (v: Row) => keep(t, v) }),
    update: (t: unknown) => ({ set: (v: Row) => ({ where: () => keep(t, v) }) }),
    delete: () => ({ where: async () => undefined }),
  };
  return { db: db as never, written };
}

/** Whatever a service calls on the others: nothing happens, nothing comes back. */
const idle = new Proxy(
  {},
  { get: (_t, name) => (name === 'then' ? undefined : async () => undefined) },
) as never;

function adding(db: never, code: Row | null = null) {
  // Without a certificate to read: the answer to the hello is not the matter here.
  const cert = { certPem: '', serial: '01', fingerprint: 'f', validUntil: new Date() };
  const pki = { signAs: async () => cert, keyFingerprint: async () => 'ab'.repeat(32) };
  const svc = new GatewayAddingService(
    db,
    pki as never,
    idle,
    idle,
    { take: async () => code } as never,
    idle,
    idle,
    { ensureRow: async () => ({ ownerGatewayId: null }), takeOwner: async () => {} } as never,
    idle,
  );
  Object.assign(svc, { log: { log() {}, warn() {} } });
  return svc;
}

const request = (networkNodes: number | null): Row => ({
  id: 'a-request',
  fingerprint: 'ab'.repeat(32),
  csrDer: Buffer.alloc(8),
  remoteIp: '192.168.1.50',
  cloudAddress: '192.168.1.10:3000',
  networkNodes,
});

describe('a gateway with nodes waits for a yes at the gateway', () => {
  it.each([
    [5, 5],
    [0, null],
    [null, null], // a hello that did not say
  ])('added from the found list with %s nodes: marked %s', async (nodes, marked) => {
    const { db, written } = stubDb([[request(nodes)]]);
    await adding(db).add('a-request', {}, 'operator');
    expect(written[0]).toMatchObject({ code: 'GW-01', waitsWithNodes: marked });
    // Where to go, and the address its page has to show there.
    expect(written[1]).toMatchObject({
      lanAddress: '192.168.1.50',
      cloudAddress: '192.168.1.10:3000',
    });
  });

  it('added before, disconnected at the gateway, says hello again: it waits again', () => {
    const now = Date.parse('2026-01-01T12:00:00Z');
    const gw = (minutesAgo: number | null, waitsWithNodes: number | null = null) => ({
      lastSeenAt: minutesAgo == null ? null : new Date(now - minutesAgo * 60_000),
      waitsWithNodes,
    });
    const hello = (networkNodes: number, pairingCode = '') => ({ networkNodes, pairingCode });
    expect(waitsAgain(gw(10), hello(5), now)).toBe(5);
    expect(waitsAgain(gw(null, 5), hello(5), now)).toBe(5);
    expect(waitsAgain(gw(10), hello(0), now)).toBeNull();
    expect(waitsAgain(gw(10), hello(5, 'K7QP-M2XD'), now)).toBeNull(); // typed at the gateway
    // It is online: an old hello somebody played again changes nothing.
    expect(waitsAgain(gw(1), hello(5), now)).toBeNull();
  });

  it('elsewhere, or behind a proxy: no address of the two is kept', () => {
    const cloudAddress = '192.168.1.10:3000';
    const none = { lanAddress: null, cloudAddress: null };
    expect(placeOf({ remoteIp: '84.20.1.7', direct: true, cloudAddress })).toEqual(none);
    expect(placeOf({ remoteIp: '192.168.1.50', direct: false, cloudAddress })).toEqual(none);
  });

  it('added with a pairing code: not marked, the code was typed at the gateway', async () => {
    const { db, written } = stubDb([]);
    await adding(db, { code: null, name: null, replacesId: null }).hello({
      csrDer: new Uint8Array(8),
      hwModel: 1,
      firmware: '1.0.0',
      pairingCode: 'K7QP-M2XD',
      networkId: 0x5c3a91e7,
      networkNodes: 5,
      nonce: new Uint8Array(16),
      remoteIp: '192.168.1.50',
      cloudAddress: '192.168.1.10:3000',
      direct: true,
    });
    expect(written[0]).toMatchObject({ code: 'GW-01', waitsWithNodes: null });
  });

  it('heard, by its status or by anything else: it has accepted', async () => {
    const seen = { lastSeenAt: new Date() };
    const { db, written } = stubDb([[seen], [seen]]);
    const calm = { publishGatewayUpdate() {} } as never;
    const svc = new GatewaysService(db, idle, idle, calm, idle, idle);
    await svc.heard('one');
    await svc.applyStatus({ id: 'two', lastSeenAt: new Date(), reportedAt: new Date() });
    expect(written).toHaveLength(2);
    for (const w of written) expect(w).toMatchObject({ waitsWithNodes: null });
  });
});

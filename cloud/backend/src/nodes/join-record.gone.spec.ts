// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// What becomes of a node's join record when the node or the
// gateway that held it goes: the node released, the gateway released, its
// board replaced.

import type { SQL } from 'drizzle-orm';
import { PgDialect } from 'drizzle-orm/pg-core';
import { beforeAll, describe, expect, it } from 'vitest';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { clearRecordHolder } from './join-record.holder.js';

// The services load `config/env.ts`, which exits the process on missing
// vars — set them, then load them.
let DevicesService: typeof import('../devices/devices.service.js').DevicesService;
let GatewaysService: typeof import('../gateways/gateways.service.js').GatewaysService;
let GatewayAddingService: typeof import('../gateways/adding.service.js').GatewayAddingService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ DevicesService } = await import('../devices/devices.service.js'));
  ({ GatewaysService } = await import('../gateways/gateways.service.js'));
  ({ GatewayAddingService } = await import('../gateways/adding.service.js'));
});

const GW = {
  id: 'a-gateway',
  code: 'GW-01',
  certFingerprint: 'fp',
  keyFingerprint: 'k',
  hwModel: 1,
};

/**
 * A database that answers the selects in turn with `selects`, every
 * `returning()` with `returned`, and keeps what was written to the node
 * registry.
 */
function stubDb(selects: unknown[][], returned: unknown[] = []) {
  const registry: Array<{ set: Record<string, unknown>; where: string; params: unknown[] }> = [];
  const rows = (r: unknown[]) =>
    Object.assign(Promise.resolve(r), { limit: async () => r, returning: async () => r });
  const db = {
    select: () => ({
      from: () => {
        const r = selects.shift() ?? [];
        return Object.assign(rows(r), { where: () => rows(r) });
      },
    }),
    update: (table: unknown) => ({
      set: (set: Record<string, unknown>) => ({
        where: (condition: SQL) => {
          if (table === nodeRegistry) {
            const { sql, params } = new PgDialect().sqlToQuery(condition);
            registry.push({ set, where: sql, params });
          }
          return rows(returned);
        },
      }),
    }),
    delete: () => ({ where: () => rows(returned) }),
    transaction: async (run: (tx: unknown) => Promise<void>) => run(db),
  };
  return { db: db as never, registry };
}

/** Whatever a service calls on the others: nothing happens, nothing comes back. */
const idle = new Proxy(
  {},
  // Not a thenable: awaited by mistake, it would never settle.
  { get: (_t, name) => (name === 'then' ? undefined : async () => undefined) },
) as never;

/** The records the gateway held stay; only their holder is forgotten. */
const HOLDER_CLEARED = {
  set: { joinRecordGateway: null },
  where: '"node_registry"."join_record_gateway" = $1',
  params: ['GW-01'],
};

describe('a node’s join record when things go away', () => {
  it('clearRecordHolder forgets the holder of that gateway’s records, not the records', async () => {
    const { db, registry } = stubDb([]);
    await clearRecordHolder(db, 'GW-01');
    expect(registry).toEqual([HOLDER_CLEARED]);
  });

  it('a node released (“Delete device”): its record is deleted with it', async () => {
    const device = { id: 'a-device', code: '128567378726f2b2' };
    const node = { eui64: Buffer.from(device.code, 'hex'), claimState: 'unclaimed' };
    const { db, registry } = stubDb([[device], [node]], [{ id: device.id }]);
    const svc = new DevicesService(
      db,
      idle,
      idle,
      idle,
      { forgetDevice: () => {} } as never,
      { removed: async () => {} } as never,
    );
    await svc.remove(device.id, 'operator');
    expect(registry).toHaveLength(1);
    expect(registry[0]!.set).toMatchObject({
      claimState: 'unclaimed',
      longRdId: null,
      joinRecord: null,
      joinRecordGateway: null,
      joinRecordAt: null,
    });
  });

  it('a gateway released: the records it held stay, without a holder', async () => {
    const { db, registry } = stubDb([[GW]], [{ id: GW.id }]);
    const calm = { clearRetained: () => {}, publishGatewayRemove: () => {} } as never;
    const svc = new GatewaysService(db, idle, idle, calm, idle, calm);
    await svc.remove(GW.id, 'operator');
    expect(registry).toEqual([HOLDER_CLEARED]);
  });

  it('a gateway’s board replaced: the same, the new board holds none of them', async () => {
    const request = { id: 'a-request', fingerprint: 'ab'.repeat(32), csrDer: Buffer.alloc(8) };
    const row = { ...GW, lanAddress: null };
    const { db, registry } = stubDb([[request]], [row]);
    const pki = {
      signAs: async () => ({
        certPem: 'pem',
        serial: '01',
        fingerprint: 'f',
        validUntil: new Date(),
      }),
    } as never;
    const gws = { get: async () => GW, announce: () => {}, bring: async () => null } as never;
    // It replaces the gateway that runs the network: the new board restores it.
    const network = {
      ensureRow: async () => ({ ownerGatewayId: GW.id }),
      restoreTo: async () => {},
    };
    const svc = new GatewayAddingService(
      db,
      pki,
      gws,
      idle,
      idle,
      idle,
      idle,
      network as never,
      idle,
    );
    await svc.add(request.id, { replacesId: GW.id }, 'operator');
    expect(registry).toEqual([HOLDER_CLEARED]);
  });
});

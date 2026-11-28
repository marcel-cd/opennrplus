// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import { gateways } from '../db/schema/gateways.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import type { NetworkService } from '../gateways/network.service.js';
import type { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import type { RealtimeGateway } from '../realtime/realtime.gateway.js';
import type { JrcMgmtService } from './jrc-mgmt.service.js';
import type { ReplayState } from './oscore-codec.js';

// The network counter, in memory. The real UPDATE is checked against Postgres.
const counter = vi.hoisted(() => ({ next: 1 }));
vi.mock('../gateways/short-addr.js', async (importOriginal) => ({
  ...(await importOriginal<typeof import('../gateways/short-addr.js')>()),
  allocateShortAddr: vi.fn(async () => {
    const next = counter.next;
    if (next > 0xefff) return null;
    counter.next = next + 1;
    return next;
  }),
}));

// `JrcService` transitively imports `config/env.ts`, which exits the
// process on missing vars — set them, then load it in `beforeAll`.
let JrcService: typeof import('./jrc.service.js').JrcService;
let allocateShortAddr: typeof import('../gateways/short-addr.js').allocateShortAddr;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ JrcService } = await import('./jrc.service.js'));
  ({ allocateShortAddr } = await import('../gateways/short-addr.js'));
});

const NETWORK = '7a1e59c6-a5ee-41f5-a950-cd6678471596';
const EUI = Buffer.from('02ce36fffee26999', 'hex');
const REPLAY: ReplayState = { highWater: 42, bitmap: 0n };

type Reg = Pick<NodeRegistryRow, 'claimState' | 'adminApproved' | 'shortAddr'> &
  Record<string, unknown>;

/**
 * One registry row behind a stub Drizzle `db`. A transaction that throws
 * leaves the row as it was, like Postgres would.
 */
function setup(reg: Reg) {
  const rowsOf = (table: unknown): unknown[] => {
    if (table === nodeRegistry) {
      return [{ ...reg, eui64: EUI, serial: 'DNR-LAB001', hwModel: null }];
    }
    if (table === gateways) return [{ code: 'GW-01' }];
    return [];
  };
  const q = {
    select: () => ({
      from: (table: unknown) => ({
        where: () => {
          const rows = rowsOf(table);
          // The roster awaits `where()` itself: committed rows only.
          const roster = rows.filter((r) => (r as Reg).claimState !== 'pending_admin');
          return Object.assign(Promise.resolve(roster), {
            limit: async () => rows,
            for: async () => rows,
          });
        },
        // Released nodes with an open UNPROVISION: none here.
        innerJoin: () => ({ where: async () => [] }),
      }),
    }),
    update: (table: unknown) => ({
      set: (values: Record<string, unknown>) => ({
        where: async () => {
          if (table === nodeRegistry) Object.assign(reg, values);
        },
      }),
    }),
    insert: () => ({ values: () => ({ onConflictDoUpdate: async () => undefined }) }),
  };
  const db = {
    ...q,
    transaction: async <T>(fn: (tx: typeof q) => Promise<T>) => {
      const before = { ...reg };
      try {
        return await fn(q);
      } catch (err) {
        for (const k of Object.keys(reg)) delete reg[k];
        Object.assign(reg, before);
        throw err;
      }
    },
  } as unknown as Db;
  const publisher = {
    publishDeviceJoined: vi.fn(async () => undefined),
    publishDevicesRoster: vi.fn(async () => undefined),
  };
  const network = {
    getOrAllocate: async () => ({
      networkId: NETWORK,
      fleetId: 7,
      fleetPan: 0x1000,
      fleetK1Key: new Uint8Array(16),
      fleetK2Key: new Uint8Array(16),
    }),
    ensureRow: async () => ({ id: NETWORK }),
  } as unknown as NetworkService;
  const realtime = { publishCacheInvalidate: vi.fn() } as unknown as RealtimeGateway;
  const jrc = new JrcService(
    db,
    publisher as unknown as MqttPublisherService,
    {} as JrcMgmtService,
    network,
    realtime,
  );
  // One Join_Request from the node as it is stored now.
  const poll = () =>
    (
      jrc as unknown as {
        runStateMachine(
          row: NodeRegistryRow,
          gw: string,
          replay: ReplayState,
        ): Promise<{ status: string; shortAddr?: number; reason?: string }>;
      }
    ).runStateMachine(
      { ...reg, eui64: EUI, serial: 'DNR-LAB001' } as unknown as NodeRegistryRow,
      'GW-01',
      REPLAY,
    );
  return { reg, poll, publisher };
}

const approved = (): Reg => ({
  claimState: 'pending_admin',
  adminApproved: true,
  shortAddr: null,
});

describe('JrcService — short addresses', () => {
  it('gives a node the next address at commit and the same one on every re-poll', async () => {
    counter.next = 5;
    vi.mocked(allocateShortAddr).mockClear();
    const t = setup(approved());

    const first = await t.poll();
    expect(first).toMatchObject({ status: 'ok', shortAddr: 5 });
    expect(t.reg).toMatchObject({ claimState: 'committed', shortAddr: 5 });

    for (let i = 0; i < 3; i++) {
      expect(await t.poll()).toMatchObject({ status: 'ok', shortAddr: 5 });
    }
    expect(allocateShortAddr).toHaveBeenCalledTimes(1);
    expect(counter.next).toBe(6);
  });

  it('keys the roster and the joined hint on the registry EUI, with the address', async () => {
    counter.next = 9;
    const t = setup(approved());
    await t.poll();
    expect(t.publisher.publishDeviceJoined).toHaveBeenCalledWith(
      'GW-01',
      expect.objectContaining({ eui64Hex: '02ce36fffee26999', serial: 'DNR-LAB001' }),
    );
    expect(t.publisher.publishDevicesRoster).toHaveBeenCalledWith(
      'GW-01',
      expect.objectContaining({
        devices: [
          { eui64Hex: '02ce36fffee26999', serial: 'DNR-LAB001', hwModel: undefined, shortAddr: 9 },
        ],
      }),
    );
  });

  it('gives a released node a new address when it rejoins', async () => {
    counter.next = 20;
    const t = setup(approved());
    expect(await t.poll()).toMatchObject({ shortAddr: 20 });
    // What DevicesService.remove writes, then the operator approves the new claim.
    Object.assign(t.reg, approved());
    expect(await t.poll()).toMatchObject({ status: 'ok', shortAddr: 21 });
  });

  it('refuses the join once the counter is used up, and stores nothing', async () => {
    counter.next = 0xf000;
    const t = setup(approved());
    const res = await t.poll();
    expect(res).toMatchObject({
      status: 'blocked',
      reason: expect.stringMatching(/short address/),
    });
    // Still waiting, no address, but the replay window moved on.
    expect(t.reg).toMatchObject({ claimState: 'pending_admin', shortAddr: null });
    expect(t.reg.oscoreReplayHighWater).toBe(42);
    expect(t.publisher.publishDevicesRoster).not.toHaveBeenCalled();
    expect(counter.next).toBe(0xf000);
  });
});

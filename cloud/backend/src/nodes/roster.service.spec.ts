// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import type { GatewayLifecycleListener, GatewaysService } from '../gateways/gateways.service.js';
import type { NetworkService } from '../gateways/network.service.js';
import type { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { deviceCodeOf, keyFingerprint } from './registry-code.js';

// `RosterService` imports `config/env.ts` through the publisher, which exits
// the process on missing vars — set them, then load it in `beforeAll`.
let RosterService: typeof import('./roster.service.js').RosterService;
let ROSTER_DECIDED_MAX: number;

beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ RosterService, ROSTER_DECIDED_MAX } = await import('./roster.service.js'));
});

const NETWORK = '7a1e59c6-a5ee-41f5-a950-cd6678471596';
const network = { ensureRow: async () => ({ id: NETWORK }) } as unknown as NetworkService;

// `select().from(table).where()` resolves to the rows given for the table.
function stubDb(rows: Map<unknown, unknown[]>): Db {
  const select = vi.fn(() => ({
    from: (table: unknown) => ({ where: async () => rows.get(table) ?? [] }),
  }));
  return { select } as unknown as Db;
}

const KEY = Buffer.alloc(64, 0xab);
const KEY_FP = keyFingerprint(KEY);
const T0 = new Date('2026-12-01T10:00:00Z');
const T1 = new Date('2026-12-01T11:00:00Z');

function row(eui64Hex: string, fields: Record<string, unknown>) {
  return {
    eui64: Buffer.from(eui64Hex, 'hex'),
    serial: null,
    hwModel: null,
    longRdId: null,
    publicKey: null,
    claimState: 'committed',
    updatedAt: T0,
    ...fields,
  };
}

// Not asked in these tests: who is told when a gateway is added or comes online.
const noGateways = { addLifecycleListener: () => {} } as unknown as GatewaysService;

describe('RosterService.publishNetworkRoster', () => {
  it('sends the joined nodes to every gateway, one without a serial too', async () => {
    const db = stubDb(
      new Map<unknown, unknown[]>([
        [gateways, [{ code: 'GW-01' }, { code: 'GW-02' }, { code: 'GW-03' }]],
        [
          nodeRegistry,
          [
            row('0011223344556677', { serial: 'DNR-0001', longRdId: 0x0102, publicKey: KEY }),
            row('128567378726f2b2', { hwModel: 64, longRdId: 0x0103 }),
          ],
        ],
      ]),
    );
    const publishDevicesRoster = vi.fn(async (gatewayCode: string) => {
      // One unreachable gateway must not keep the others on a stale roster.
      if (gatewayCode === 'GW-02') throw new Error('broker down');
    });
    const roster = new RosterService(
      db,
      { publishDevicesRoster } as unknown as MqttPublisherService,
      network,
      noGateways,
    );

    await expect(roster.publishNetworkRoster()).resolves.toBeUndefined();

    expect(publishDevicesRoster.mock.calls.map((c) => c[0])).toEqual(['GW-01', 'GW-02', 'GW-03']);
    expect(publishDevicesRoster).toHaveBeenLastCalledWith('GW-03', {
      networkId: NETWORK,
      generatedAt: expect.any(Date),
      devices: [
        {
          eui64Hex: '0011223344556677',
          serial: 'DNR-0001',
          hwModel: undefined,
          longRdId: 0x0102,
          state: 'joined',
        },
        {
          eui64Hex: '128567378726f2b2',
          serial: undefined,
          hwModel: 64,
          longRdId: 0x0103,
          state: 'joined',
        },
      ],
    });
  });
});

describe('RosterService.entries (plan 3.4d1)', () => {
  it('lists Known, approved and blocked after the joined, Known and approved with the key', async () => {
    const db = stubDb(
      new Map<unknown, unknown[]>([
        [
          nodeRegistry,
          [
            row('0000000000000001', { claimState: 'unclaimed', publicKey: KEY, serial: 'DNR-K1' }),
            row('0000000000000002', { claimState: 'blocked', publicKey: KEY, longRdId: 0x0105 }),
            row('0000000000000003', { longRdId: 0x0104 }),
            row('0000000000000004', { claimState: 'pending_admin', publicKey: KEY }),
          ],
        ],
      ]),
    );
    const roster = new RosterService(db, {} as MqttPublisherService, network, noGateways);
    const out = await roster.entries();
    expect(out.map((e) => [e.eui64Hex.slice(-1), e.state, e.keyFpHex, e.longRdId])).toEqual([
      ['3', 'joined', undefined, 0x0104],
      ['4', 'approved', KEY_FP, undefined],
      ['2', 'blocked', undefined, undefined],
      ['1', 'known', KEY_FP, undefined],
    ]);
  });

  it('keeps the gateway to ROSTER_DECIDED_MAX decided-on nodes, the newest Known first', async () => {
    const known = Array.from({ length: ROSTER_DECIDED_MAX + 2 }, (_, i) =>
      row(i.toString(16).padStart(16, '0'), {
        claimState: 'unclaimed',
        publicKey: KEY,
        updatedAt: i === ROSTER_DECIDED_MAX + 1 ? T1 : T0,
      }),
    );
    const db = stubDb(new Map<unknown, unknown[]>([[nodeRegistry, known]]));
    const out = await new RosterService(
      db,
      {} as MqttPublisherService,
      network,
      noGateways,
    ).entries();
    expect(out).toHaveLength(ROSTER_DECIDED_MAX);
    expect(out[0]?.eui64Hex).toBe((ROSTER_DECIDED_MAX + 1).toString(16).padStart(16, '0'));
  });
});

describe('deviceCodeOf', () => {
  it('is the serial, else the EUI-64 in hex', () => {
    const eui64 = Buffer.from('128567378726f2b2', 'hex');
    expect(deviceCodeOf({ serial: 'DNR-0001', eui64 })).toBe('DNR-0001');
    expect(deviceCodeOf({ serial: null, eui64 })).toBe('128567378726f2b2');
  });
});

describe('RosterService: a gateway added or back online', () => {
  it('gets the roster by itself: none is left at the broker for a gateway that was removed', async () => {
    const db = stubDb(
      new Map<unknown, unknown[]>([
        [gateways, [{ code: 'GW-07' }]],
        [nodeRegistry, [row('128567378726f2b2', { hwModel: 64, longRdId: 0x0103 })]],
      ]),
    );
    const publishDevicesRoster = vi.fn(async (_code: string, _roster: unknown) => {});
    let told: GatewayLifecycleListener | undefined;
    const gws = {
      addLifecycleListener: (l: GatewayLifecycleListener) => {
        told = l;
      },
    } as unknown as GatewaysService;
    const roster = new RosterService(
      db,
      { publishDevicesRoster } as unknown as MqttPublisherService,
      network,
      gws,
    );
    await roster.onApplicationBootstrap();
    publishDevicesRoster.mockClear();

    await told?.enrolled('the-id-of-gw-07');
    expect(publishDevicesRoster).toHaveBeenCalledTimes(1);
    expect(publishDevicesRoster.mock.calls[0]?.[0]).toBe('GW-07');
    await told?.online('the-id-of-gw-07');
    expect(publishDevicesRoster).toHaveBeenCalledTimes(2);
  });
});

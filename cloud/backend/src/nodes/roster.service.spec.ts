// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import type { NetworkService } from '../gateways/network.service.js';
import type { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { deviceCodeOf } from './registry-code.js';

// `RosterService` imports `config/env.ts` through the publisher, which exits
// the process on missing vars — set them, then load it in `beforeAll`.
let RosterService: typeof import('./roster.service.js').RosterService;

beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ RosterService } = await import('./roster.service.js'));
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

describe('RosterService.publishNetworkRoster', () => {
  it('sends the joined nodes to every gateway, one without a serial too', async () => {
    const db = stubDb(
      new Map<unknown, unknown[]>([
        [gateways, [{ code: 'GW-01' }, { code: 'GW-02' }, { code: 'GW-03' }]],
        [
          nodeRegistry,
          [
            {
              eui64: Buffer.from('0011223344556677', 'hex'),
              serial: 'DNR-0001',
              hwModel: null,
              longRdId: 0x0102,
            },
            {
              eui64: Buffer.from('128567378726f2b2', 'hex'),
              serial: null,
              hwModel: 64,
              longRdId: 0x0103,
            },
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
    );

    await expect(roster.publishNetworkRoster()).resolves.toBeUndefined();

    expect(publishDevicesRoster.mock.calls.map((c) => c[0])).toEqual(['GW-01', 'GW-02', 'GW-03']);
    expect(publishDevicesRoster).toHaveBeenLastCalledWith('GW-03', {
      networkId: NETWORK,
      generatedAt: expect.any(Date),
      devices: [
        { eui64Hex: '0011223344556677', serial: 'DNR-0001', hwModel: undefined, longRdId: 0x0102 },
        { eui64Hex: '128567378726f2b2', serial: undefined, hwModel: 64, longRdId: 0x0103 },
      ],
    });
  });
});

describe('deviceCodeOf', () => {
  it('is the serial, else the EUI-64 in hex', () => {
    const eui64 = Buffer.from('128567378726f2b2', 'hex');
    expect(deviceCodeOf({ serial: 'DNR-0001', eui64 })).toBe('DNR-0001');
    expect(deviceCodeOf({ serial: null, eui64 })).toBe('128567378726f2b2');
  });
});

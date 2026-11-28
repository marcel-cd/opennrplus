// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeMgmtCommands } from '../db/schema/node-mgmt.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import type { NetworkService } from '../gateways/network.service.js';
import type { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import type { RealtimeGateway } from '../realtime/realtime.gateway.js';
import type { JrcMgmtService } from './jrc-mgmt.service.js';

// `JrcService` transitively imports `config/env.ts`, which exits the
// process on missing vars — set them, then load it in `beforeAll`.
let JrcService: typeof import('./jrc.service.js').JrcService;

beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ JrcService } = await import('./jrc.service.js'));
});

const NETWORK = '7a1e59c6-a5ee-41f5-a950-cd6678471596';
const network = { ensureRow: async () => ({ id: NETWORK }) } as unknown as NetworkService;
const realtime = { publishCacheInvalidate: () => undefined } as unknown as RealtimeGateway;

// `select().from(table)[.innerJoin()].where()` resolves to the rows given
// for the `from` table.
function stubDb(rows: Map<unknown, unknown[]>): Db {
  const select = vi.fn(() => ({
    from: (table: unknown) => {
      const where = async () => rows.get(table) ?? [];
      return { where, innerJoin: () => ({ where }) };
    },
  }));
  return { select } as unknown as Db;
}

describe('JrcService.publishNetworkRoster', () => {
  it('re-publishes the committed roster to every gateway', async () => {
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
              shortAddr: 0x0102,
            },
          ],
        ],
      ]),
    );
    const publishDevicesRoster = vi.fn(async (gatewayCode: string) => {
      // One unreachable gateway must not keep the others on a stale roster.
      if (gatewayCode === 'GW-02') throw new Error('broker down');
    });
    const jrc = new JrcService(
      db,
      { publishDevicesRoster } as unknown as MqttPublisherService,
      {} as JrcMgmtService,
      network,
      realtime,
    );

    await expect(jrc.publishNetworkRoster()).resolves.toBeUndefined();

    expect(publishDevicesRoster.mock.calls.map((c) => c[0])).toEqual(['GW-01', 'GW-02', 'GW-03']);
    expect(publishDevicesRoster).toHaveBeenLastCalledWith('GW-03', {
      networkId: NETWORK,
      generatedAt: expect.any(Date),
      devices: [
        { eui64Hex: '0011223344556677', serial: 'DNR-0001', hwModel: undefined, shortAddr: 0x0102 },
      ],
    });
  });

  it('publishes an empty roster once the last node left', async () => {
    const db = stubDb(new Map<unknown, unknown[]>([[gateways, [{ code: 'GW-01' }]]]));
    const publishDevicesRoster = vi.fn(async () => undefined);
    const jrc = new JrcService(
      db,
      { publishDevicesRoster } as unknown as MqttPublisherService,
      {} as JrcMgmtService,
      network,
      realtime,
    );
    await jrc.publishNetworkRoster();
    expect(publishDevicesRoster).toHaveBeenCalledWith(
      'GW-01',
      expect.objectContaining({ devices: [] }),
    );
  });

  it('keeps a released node under its old address until its UNPROVISION closes', async () => {
    const live = {
      eui64: Buffer.from('0011223344556677', 'hex'),
      serial: 'DNR-0001',
      hwModel: 65,
      shortAddr: 0x0005,
    };
    const db = stubDb(
      new Map<unknown, unknown[]>([
        [gateways, [{ code: 'GW-01' }]],
        [nodeRegistry, [live]],
        [
          nodeMgmtCommands,
          [
            {
              eui64: Buffer.from('f4ce36e991e26999', 'hex'),
              serial: 'DNR-0002',
              hwModel: 65,
              shortAddr: 0x0004,
            },
            // Re-committed meanwhile: the registry row wins.
            { ...live, shortAddr: 0x0002 },
          ],
        ],
      ]),
    );
    const publishDevicesRoster = vi.fn(async () => undefined);
    const jrc = new JrcService(
      db,
      { publishDevicesRoster } as unknown as MqttPublisherService,
      {} as JrcMgmtService,
      network,
      realtime,
    );
    await jrc.publishNetworkRoster();
    expect(publishDevicesRoster).toHaveBeenCalledWith(
      'GW-01',
      expect.objectContaining({
        devices: [
          { eui64Hex: '0011223344556677', serial: 'DNR-0001', hwModel: 65, shortAddr: 0x0005 },
          { eui64Hex: 'f4ce36e991e26999', serial: 'DNR-0002', hwModel: 65, shortAddr: 0x0004 },
        ],
      }),
    );
  });
});

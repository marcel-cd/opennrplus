// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import { gateways } from '../db/schema/gateways.js';

const allocate = vi.hoisted(() => ({ next: 1 as number | null }));
vi.mock('./short-addr.js', async (importOriginal) => ({
  ...(await importOriginal<typeof import('./short-addr.js')>()),
  allocateShortAddr: vi.fn(async () => allocate.next),
}));

// The service imports `db.module`, which reads `config/env.ts`.
let NetworkService: typeof import('./network.service.js').NetworkService;
let allocateShortAddr: typeof import('./short-addr.js').allocateShortAddr;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ NetworkService } = await import('./network.service.js'));
  ({ allocateShortAddr } = await import('./short-addr.js'));
});

const GATEWAY = '6a480a9b-986a-4213-b63d-c95fadb0957b';

// One gateway row (or none) behind a stub transaction.
function setup(row: { shortAddr: number | null } | null) {
  const stored: Array<Record<string, unknown>> = [];
  const tx = {
    select: () => ({ from: () => ({ where: () => ({ for: async () => (row ? [row] : []) }) }) }),
    update: (table: unknown) => ({
      set: (values: Record<string, unknown>) => ({
        where: async () => {
          if (table === gateways) {
            stored.push(values);
            if (row) Object.assign(row, values);
          }
        },
      }),
    }),
  };
  const db = { transaction: async (fn: (t: typeof tx) => unknown) => fn(tx) } as unknown as Db;
  const svc = new NetworkService(db);
  Object.assign(svc, { log: { log() {} } });
  return { svc, stored };
}

describe('NetworkService.gatewayShortAddr', () => {
  it('allocates at the first enrol and keeps the address on every re-enrol', async () => {
    vi.mocked(allocateShortAddr).mockClear();
    allocate.next = 4;
    const t = setup({ shortAddr: null });
    expect(await t.svc.gatewayShortAddr(GATEWAY)).toBe(4);
    expect(t.stored).toEqual([{ shortAddr: 4 }]);

    allocate.next = 5;
    expect(await t.svc.gatewayShortAddr(GATEWAY)).toBe(4);
    expect(allocateShortAddr).toHaveBeenCalledTimes(1);
    expect(t.stored).toHaveLength(1);
  });

  it('returns null when the network has none left, and stores nothing', async () => {
    allocate.next = null;
    const t = setup({ shortAddr: null });
    expect(await t.svc.gatewayShortAddr(GATEWAY)).toBeNull();
    expect(t.stored).toEqual([]);
  });

  it('allocates nothing for a gateway row that is gone', async () => {
    vi.mocked(allocateShortAddr).mockClear();
    const t = setup(null);
    expect(await t.svc.gatewayShortAddr(GATEWAY)).toBeNull();
    expect(allocateShortAddr).not.toHaveBeenCalled();
  });
});

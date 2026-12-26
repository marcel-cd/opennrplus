// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { beforeAll, describe, expect, it, vi } from 'vitest';

const OWNER = '6a480a9b-986a-4213-b63d-c95fadb0957b';
const FOLLOWER = '0d5c2f0e-3f0b-4a53-9a27-0f6f0a1f7b11';

vi.mock('../gateways/network-followers.js', () => ({
  ownerId: async () => OWNER,
  followersOf: async () => ({ count: 1 }),
}));

// The service imports the realtime gateway, which loads `config/env.ts`;
// that exits the process on missing vars — set them, then load it.
let NodeRemovedService: typeof import('./node-removed.service.js').NodeRemovedService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ NodeRemovedService } = await import('./node-removed.service.js'));
});

/** How often the owner is asked for new keys. */
async function asked(row: { by: string; state: string } | undefined, at?: string) {
  const requestRekey = vi.fn(async () => 1);
  const db = {
    select: () => ({ from: () => ({ where: () => ({ limit: async () => (row ? [row] : []) }) }) }),
  };
  const svc = new NodeRemovedService(
    db as never,
    { requestRekey } as never,
    { publishFor: async () => true } as never,
    { record: async () => {} } as never,
    { publishCacheInvalidate: () => {} } as never,
  );
  await svc.removed(new Uint8Array(8), 'a node removed', null, at);
  return requestRekey.mock.calls.length;
}

describe('a node is removed: who changes the network’s keys (K2)', () => {
  it('the owner took it out itself, or has it in its registry: no one asks', async () => {
    expect(await asked({ by: OWNER, state: 'committed' }, OWNER)).toBe(0);
    expect(await asked({ by: OWNER, state: 'committed' }, FOLLOWER)).toBe(0);
    expect(await asked({ by: OWNER, state: 'unclaimed' })).toBe(0); // released in the cloud
    expect(await asked({ by: OWNER, state: 'blocked' })).toBe(0);
  });

  it('only a follower had it: the owner is asked', async () => {
    expect(await asked({ by: FOLLOWER, state: 'committed' }, FOLLOWER)).toBe(1);
    expect(await asked({ by: FOLLOWER, state: 'unclaimed' })).toBe(1);
    expect(await asked(undefined, FOLLOWER)).toBe(1);
  });

  it('a follower removed one the cloud never had as joined there: the owner’s earlier time with it does not count', async () => {
    expect(await asked({ by: OWNER, state: 'pending_admin' }, FOLLOWER)).toBe(1);
    expect(await asked({ by: OWNER, state: 'unclaimed' }, FOLLOWER)).toBe(1);
  });
});

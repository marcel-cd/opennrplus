// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { RealtimeGateway } from '../realtime/realtime.gateway.js';
import type { RosterService } from './roster.service.js';

// The services import the realtime gateway, which loads `config/env.ts`;
// that exits the process on missing vars — set them, then load them.
let ApprovalsService: typeof import('./approvals.service.js').ApprovalsService;
let ApprovalsController: typeof import('./approvals.controller.js').ApprovalsController;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ ApprovalsService } = await import('./approvals.service.js'));
  ({ ApprovalsController } = await import('./approvals.controller.js'));
});

const EUI = '128567378726f2b2';
const RECORD = Buffer.alloc(96, 0x5a);
const joined = {
  eui64: Buffer.from(EUI, 'hex'),
  serial: null,
  claimState: 'committed',
  adminApproved: false,
  blockedReason: null,
  claimStateChangedAt: new Date('2026-12-07T12:00:00Z'),
  publicKey: Buffer.alloc(64, 0xab),
  // Not selected by the service; here to show that it would not be passed on.
  joinRecord: RECORD,
  joinRecordGateway: 'GW-01',
};

/** Every select finds `rows`; the columns asked for and the updates' values are kept. */
function harness(rows: unknown[]) {
  const selected: object[] = [];
  const updates: Record<string, unknown>[] = [];
  const found = Object.assign(Promise.resolve(rows), {
    orderBy: async () => rows,
    limit: async () => rows,
  });
  const db = {
    select: (columns: object) => {
      selected.push(columns);
      return { from: () => ({ where: () => found }) };
    },
    update: () => ({
      set: (v: Record<string, unknown>) => ({
        where: async () => {
          updates.push(v);
        },
      }),
    }),
  } as unknown as Db;
  const roster = { publishNetworkRoster: vi.fn(async () => {}) };
  const nodeRemoved = { removed: vi.fn(async () => {}) };
  const svc = new ApprovalsService(
    db,
    { publishCacheInvalidate: vi.fn() } as unknown as RealtimeGateway,
    roster as unknown as RosterService,
    nodeRemoved as never,
  );
  return { svc, selected, updates, roster, nodeRemoved };
}

describe('pending joins and a node’s join record', () => {
  it('the list neither selects the record nor passes it on', async () => {
    const { svc, selected } = harness([{ ...joined, claimState: 'blocked' }]);
    const out = await new ApprovalsController(svc).pending();
    expect(out).toHaveLength(1);
    expect(out[0]).toMatchObject({ eui64: EUI, claimState: 'blocked' });
    expect(selected[0]).toHaveProperty('publicKey');
    expect(selected[0]).not.toHaveProperty('joinRecord');
    const json = JSON.stringify(out);
    expect(json).not.toContain('joinRecord');
    expect(json).not.toContain(RECORD.toString('hex'));
    expect(json).not.toContain(RECORD.toString('base64'));
  });

  it('a node that asks: its hardware model and the gateway it asked at', async () => {
    const asks = { ...joined, claimState: 'pending_admin', hwModel: 64, gatewayCode: 'GW-02' };
    const { svc, selected } = harness([asks]);
    const [out] = await new ApprovalsController(svc).pending();
    expect(out).toMatchObject({ eui64: EUI, hwModel: 64, gatewayCode: 'GW-02' });
    expect(selected[0]).toHaveProperty('gatewayCode');
  });

  it('a joined node the operator blocks leaves no record behind', async () => {
    const { svc, updates, roster, nodeRemoved } = harness([joined]);
    expect((await svc.reject(joined.eui64, 'stolen')).ok).toBe(true);
    expect(updates[0]).toMatchObject({
      claimState: 'blocked',
      joinRecord: null,
      joinRecordGateway: null,
      joinRecordAt: null,
    });
    // The roster takes it out at the gateways; the one that runs the
    // network changes the keys then (J3, K2), asked for a node only a
    // follower held.
    expect(roster.publishNetworkRoster).toHaveBeenCalled();
    expect(nodeRemoved.removed).toHaveBeenCalled();
  });
});

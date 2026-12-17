// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { JoinNodeUplink } from '@opennrplus/shared';
import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { RealtimeGateway } from '../realtime/realtime.gateway.js';
import type { JoinRecordService } from './join-record.service.js';
import type { RosterService } from './roster.service.js';

// The service imports the realtime gateway, which loads `config/env.ts`;
// that exits the process on missing vars — set them, then load it.
let JoinReportService: typeof import('./join-report.service.js').JoinReportService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ JoinReportService } = await import('./join-report.service.js'));
});

const EUI = '128567378726f2b2';
const KEY = 'ab'.repeat(64);

/**
 * The registry row the first select finds (or none), then what `later`
 * selects find (a released device); the upserts' and updates' values are kept.
 */
function stubDb(row: Record<string, unknown> | undefined, later: unknown[][] = []) {
  const upserts: Record<string, unknown>[] = [];
  const updates: Record<string, unknown>[] = [];
  const found = [row ? [row] : [], ...later];
  const db = {
    select: () => ({ from: () => ({ where: () => ({ limit: async () => found.shift() ?? [] }) }) }),
    insert: () => ({
      values: (v: Record<string, unknown>) => ({
        onConflictDoUpdate: async () => {
          upserts.push(v);
        },
      }),
    }),
    update: () => ({
      set: (v: Record<string, unknown>) => ({
        where: () => {
          updates.push(v);
          return Object.assign(Promise.resolve([]), { returning: async () => [] });
        },
      }),
    }),
    transaction: async (run: (tx: unknown) => Promise<void>) => run(db),
  } as unknown as Db;
  return { db, upserts, updates };
}

function service(db: Db) {
  const roster = { publishNetworkRoster: vi.fn(async () => {}) };
  const realtime = { publishCacheInvalidate: vi.fn() };
  const records = { reported: vi.fn(async () => {}), need: vi.fn(async () => {}) };
  const svc = new JoinReportService(
    db,
    roster as unknown as RosterService,
    realtime as unknown as RealtimeGateway,
    records as unknown as JoinRecordService,
    { removed: async () => {} } as never,
  );
  return { svc, roster, records, realtime };
}

const pending: JoinNodeUplink = {
  ts: new Date(),
  change: 'pending',
  eui64Hex: EUI,
  publicKeyHex: KEY,
  longRdId: 0,
  hwModel: 64,
  keyIndex: 0,
};

describe('JoinReportService: a pending node', () => {
  it('waits as pending_admin with the key it asked with, a new row', async () => {
    const { db, upserts } = stubDb(undefined);
    const { svc, roster, realtime } = service(db);
    expect((await svc.onNode('gw', 'GW-01', pending)).changed).toBe(true);
    // The joining panel's list of nodes that ask follows at once.
    expect(realtime.publishCacheInvalidate).toHaveBeenCalledWith(['pending-claims']);
    expect(upserts[0]).toMatchObject({
      claimState: 'pending_admin',
      adminApproved: false,
      publicKey: Buffer.from(KEY, 'hex'),
      hwModel: 64,
    });
    expect(roster.publishNetworkRoster).toHaveBeenCalled();
  });

  it('asked again with the same key changes nothing, an approval holds', async () => {
    const { db, upserts } = stubDb({
      eui64: Buffer.from(EUI, 'hex'),
      claimState: 'pending_admin',
      adminApproved: true,
      publicKey: Buffer.from(KEY, 'hex'),
    });
    const { svc, realtime } = service(db);
    expect((await svc.onNode('gw', 'GW-01', pending)).changed).toBe(false);
    expect(upserts).toHaveLength(0);
    expect(realtime.publishCacheInvalidate).not.toHaveBeenCalled();
  });

  it('with another key the approval no longer holds', async () => {
    const { db, upserts } = stubDb({
      eui64: Buffer.from(EUI, 'hex'),
      claimState: 'pending_admin',
      adminApproved: true,
      publicKey: Buffer.alloc(64, 0xcd),
    });
    expect((await service(db).svc.onNode('gw', 'GW-01', pending)).changed).toBe(true);
    expect(upserts[0]).toMatchObject({ adminApproved: false, publicKey: Buffer.from(KEY, 'hex') });
  });

  it('a blocked or committed node stays as it is', async () => {
    for (const claimState of ['blocked', 'committed']) {
      const { db, upserts } = stubDb({ eui64: Buffer.from(EUI, 'hex'), claimState });
      expect((await service(db).svc.onNode('gw', 'GW-01', pending)).changed).toBe(false);
      expect(upserts).toHaveLength(0);
    }
  });
});

describe('JoinReportService: a member’s join record', () => {
  const RECORD = '5a'.repeat(96);
  const joined = {
    eui64: Buffer.from(EUI, 'hex'),
    serial: null,
    claimState: 'committed',
    longRdId: 0x0102,
    publicKey: Buffer.from(KEY, 'hex'),
  };
  const report = (change: JoinNodeUplink['change']): JoinNodeUplink => ({
    ...pending,
    change,
    longRdId: 0x0102,
    joinRecordHex: RECORD,
  });

  it('a join: the registry as before, then the record with the row from before', async () => {
    const { db, upserts } = stubDb(undefined);
    const { svc, records, realtime } = service(db);
    expect((await svc.onNode('gw', 'GW-01', report('admitted'))).changed).toBe(true);
    // An approved node leaves the list of nodes that ask at once.
    expect(realtime.publishCacheInvalidate).toHaveBeenCalledWith(['pending-claims']);
    expect(upserts[0]).toMatchObject({ claimState: 'committed', longRdId: 0x0102 });
    // The record is no value of the registry's statement.
    expect(upserts[0]).not.toHaveProperty('joinRecord');
    expect(records.reported).toHaveBeenCalledWith('GW-01', report('admitted'), undefined);
  });

  it('keys and record of a joined node: the record, nothing else of the registry', async () => {
    for (const change of ['keys', 'record'] as const) {
      const { db, upserts } = stubDb(joined);
      const { svc, records, roster } = service(db);
      expect(await svc.onNode('gw', 'GW-01', report(change))).toEqual({
        changed: false,
        released: false,
      });
      expect(records.reported).toHaveBeenCalledWith('GW-01', report(change), joined);
      expect(upserts).toHaveLength(0);
      expect(roster.publishNetworkRoster).not.toHaveBeenCalled();
    }
  });

  it('no record for a node that is not joined here', async () => {
    for (const change of ['keys', 'record'] as const) {
      for (const row of [undefined, { ...joined, claimState: 'unclaimed' }]) {
        const { svc, records } = service(stubDb(row).db);
        await svc.onNode('gw', 'GW-01', report(change));
        expect(records.reported).not.toHaveBeenCalled();
      }
    }
  });

  it('a sync of a node the operator released brings no record back', async () => {
    const released = { ...joined, claimState: 'unclaimed' };
    const { db, upserts } = stubDb(released, [[{ id: 'its released device' }]]);
    const { svc, records } = service(db);
    expect((await svc.onNode('gw', 'GW-01', report('sync'))).changed).toBe(false);
    expect(upserts).toHaveLength(0);
    expect(records.reported).not.toHaveBeenCalled();
  });

  it('a gateway’s question goes to the record service and changes nothing', async () => {
    const { db, upserts, updates } = stubDb(joined);
    const { svc, records, roster } = service(db);
    const need: JoinNodeUplink = { ...pending, change: 'need', publicKeyHex: undefined };
    expect((await svc.onNode('gw-id', 'GW-02', need)).changed).toBe(false);
    expect(records.need).toHaveBeenCalledWith({ id: 'gw-id', code: 'GW-02' }, need, joined);
    expect(upserts).toHaveLength(0);
    expect(updates).toHaveLength(0);
    expect(roster.publishNetworkRoster).not.toHaveBeenCalled();
  });

  it('a node removed at its gateway leaves no record behind', async () => {
    const { db, updates } = stubDb(joined);
    const out = await service(db).svc.onNode('gw', 'GW-01', { ...report('removed') });
    expect(out).toEqual({ changed: true, released: true });
    expect(updates[0]).toMatchObject({
      claimState: 'unclaimed',
      joinRecord: null,
      joinRecordGateway: null,
      joinRecordAt: null,
    });
  });
});

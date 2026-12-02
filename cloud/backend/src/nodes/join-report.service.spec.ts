// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { JoinNodeUplink } from '@opennrplus/shared';
import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { RealtimeGateway } from '../realtime/realtime.gateway.js';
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

/** The registry row the select finds (or none); the upsert's values are kept. */
function stubDb(row: Record<string, unknown> | undefined) {
  const upserts: Record<string, unknown>[] = [];
  const db = {
    select: () => ({ from: () => ({ where: () => ({ limit: async () => (row ? [row] : []) }) }) }),
    insert: () => ({
      values: (v: Record<string, unknown>) => ({
        onConflictDoUpdate: async () => {
          upserts.push(v);
        },
      }),
    }),
  } as unknown as Db;
  return { db, upserts };
}

function service(db: Db) {
  const roster = { publishNetworkRoster: vi.fn(async () => {}) };
  const realtime = { publishCacheInvalidate: vi.fn() };
  const svc = new JoinReportService(
    db,
    roster as unknown as RosterService,
    realtime as unknown as RealtimeGateway,
  );
  return { svc, roster };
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

describe('JoinReportService: a pending node (plan 3.4d2)', () => {
  it('waits as pending_admin with the key it asked with, a new row', async () => {
    const { db, upserts } = stubDb(undefined);
    const { svc, roster } = service(db);
    expect((await svc.onNode('gw', 'GW-01', pending)).changed).toBe(true);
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
    expect((await service(db).svc.onNode('gw', 'GW-01', pending)).changed).toBe(false);
    expect(upserts).toHaveLength(0);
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

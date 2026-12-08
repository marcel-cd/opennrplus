// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { BadRequestException, ConflictException } from '@nestjs/common';
import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { RosterService } from '../nodes/roster.service.js';
import type { RealtimeGateway } from '../realtime/realtime.gateway.js';

const realtime = { publishCacheInvalidate: vi.fn() } as unknown as RealtimeGateway;
const roster = { publishNetworkRoster: vi.fn(async () => {}) } as unknown as RosterService;

// The service imports the realtime gateway, which loads `config/env.ts`;
// that exits the process on missing vars — set them, then load it.
let LabRegistryService: typeof import('./lab-registry.service.js').LabRegistryService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ LabRegistryService } = await import('./lab-registry.service.js'));
});

/** A Drizzle `db` stub: `returning()` yields the given rows or throws. */
function stubDb(returnValue: { ok?: unknown[]; throws?: unknown }): Db {
  const returning = vi.fn(async () => {
    if ('throws' in returnValue) throw returnValue.throws;
    return returnValue.ok ?? [];
  });
  const values = vi.fn(() => ({ returning }));
  const insert = vi.fn(() => ({ values }));
  const orderBy = vi.fn(async () => returnValue.ok ?? []);
  const from = vi.fn(() => ({ orderBy }));
  const select = vi.fn(() => ({ from }));
  return { insert, select } as unknown as Db;
}

// The Responder's static key of RFC 9529 trace 2 (x || y); its fingerprint
// is pinned in firmware/join/tests/edhoc too, so node and cloud agree.
const PK =
  'bbc34960526ea4d32e940cad2a234148ddc21791a12afbcbac93622046dd44f0' +
  '4519e257236b2a0ce2023f0931f1f386ca7afda64fcde0108c224c51eabf6072';
const FINGERPRINT = '3263d2d66636fe5e9970b93c9440476d';

const SAMPLE_INPUT = {
  serial: 'DNR-LAB001',
  eui64: '0102030405060708',
  publicKeyHex: PK,
  hwModel: 64,
} as const;

const ROW = {
  serial: 'DNR-LAB001',
  eui64: Buffer.from('0102030405060708', 'hex'),
  publicKey: Buffer.from(PK, 'hex'),
  pskJrc: null,
  hwModel: 64,
  longRdId: null,
  cloudOscoreSsn: 0,
  claimState: 'unclaimed' as const,
  claimStateChangedAt: new Date(),
  adminApproved: false,
  oscoreReplayHighWater: 0,
  oscoreReplayBitmap: Buffer.alloc(8),
  blockedReason: null,
  createdAt: new Date('2026-12-01T12:00:00Z'),
  updatedAt: new Date('2026-12-01T12:00:00Z'),
};

describe('LabRegistryService.register', () => {
  it('stores the public key and answers with its fingerprint, never a secret', async () => {
    const db = stubDb({ ok: [ROW] });
    const out = await new LabRegistryService(db, realtime, roster).register(SAMPLE_INPUT);
    const values = (db.insert as unknown as ReturnType<typeof vi.fn>).mock.results[0]?.value
      .values as ReturnType<typeof vi.fn>;
    const inserted = values.mock.calls[0]?.[0];

    expect(inserted).toMatchObject({ serial: 'DNR-LAB001', hwModel: 64 });
    expect(Buffer.from(inserted.publicKey).toString('hex')).toBe(PK);
    expect(inserted).not.toHaveProperty('pskJrc');
    expect(out.publicKeyHex).toBe(PK);
    expect(out.keyFingerprint).toBe(FINGERPRINT);
    expect(out.claimState).toBe('unclaimed');
    expect(out).not.toHaveProperty('pskJrc');
  });

  it('never answers with the record of a node’s join (plan 2.9)', async () => {
    const record = Buffer.alloc(96, 0x5a);
    const withRecord = { ...ROW, joinRecord: record, joinRecordGateway: 'GW-01' };
    const leaked = (out: unknown) =>
      JSON.stringify(out).includes(record.toString('hex')) ||
      JSON.stringify(out).includes(record.toString('base64')) ||
      JSON.stringify(out).includes('joinRecord');

    // Registered: the columns asked back from the database leave it out.
    const db = stubDb({ ok: [withRecord] });
    const svc = new LabRegistryService(db, realtime, roster);
    expect(leaked(await svc.register(SAMPLE_INPUT))).toBe(false);
    const values = (db.insert as unknown as ReturnType<typeof vi.fn>).mock.results[0]?.value
      .values as ReturnType<typeof vi.fn>;
    const returning = values.mock.results[0]?.value.returning as ReturnType<typeof vi.fn>;
    expect(returning.mock.calls[0]?.[0]).toHaveProperty('publicKey');
    expect(returning.mock.calls[0]?.[0]).not.toHaveProperty('joinRecord');

    // Listed: not selected, and were it there, not passed on.
    const orderBy = vi.fn(async () => [{ row: withRecord, gateway: 'GW-01' }]);
    const select = vi.fn((_columns: { row: object }) => ({
      from: () => ({ leftJoin: () => ({ orderBy }) }),
    }));
    const list = await new LabRegistryService({ select } as unknown as Db, realtime, roster).list();
    expect(list).toHaveLength(1);
    expect(list[0]).toMatchObject({ eui64: '0102030405060708', admittedBy: 'GW-01' });
    expect(leaked(list)).toBe(false);
    expect(select.mock.calls[0]?.[0].row).toHaveProperty('publicKey');
    expect(select.mock.calls[0]?.[0].row).not.toHaveProperty('joinRecord');
  });

  it('refuses a key that is not a point on P-256', async () => {
    const svc = new LabRegistryService(stubDb({ ok: [ROW] }), realtime, roster);
    const bad = `${PK.slice(0, 126)}${PK.endsWith('72') ? '73' : '72'}`;
    await expect(svc.register({ ...SAMPLE_INPUT, publicKeyHex: bad })).rejects.toBeInstanceOf(
      BadRequestException,
    );
  });

  it('maps a PG unique_violation (23505) to ConflictException', async () => {
    const pgErr = Object.assign(new Error('duplicate key value violates unique constraint'), {
      code: '23505',
    });
    const svc = new LabRegistryService(stubDb({ throws: pgErr }), realtime, roster);
    await expect(svc.register(SAMPLE_INPUT)).rejects.toBeInstanceOf(ConflictException);
  });

  it('still maps to ConflictException when the pg error is wrapped (Drizzle)', async () => {
    // Drizzle bubbles the pg error as `.cause` of a DrizzleQueryError.
    const pgErr = Object.assign(new Error('duplicate key value violates unique constraint'), {
      code: '23505',
    });
    const wrapped = Object.assign(new Error('Failed query: insert into ...'), {
      name: 'DrizzleQueryError',
      cause: pgErr,
    });
    const svc = new LabRegistryService(stubDb({ throws: wrapped }), realtime, roster);
    await expect(svc.register(SAMPLE_INPUT)).rejects.toBeInstanceOf(ConflictException);
  });

  it('passes non-PG errors through unchanged', async () => {
    const svc = new LabRegistryService(
      stubDb({ throws: new Error('connection refused') }),
      realtime,
      roster,
    );
    await expect(svc.register(SAMPLE_INPUT)).rejects.toThrow('connection refused');
  });
});

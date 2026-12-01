// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { BadRequestException, ConflictException } from '@nestjs/common';
import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { RealtimeGateway } from '../realtime/realtime.gateway.js';

/**
 * Build a stubbed Drizzle `db` that returns whatever `returning()` is
 * configured to yield — either a row array (success) or a throw. The
 * surface area is small enough that hand-rolling beats pulling in a
 * full pg-mem harness for these tests; happy-path + uniqueness-bounce
 * + wrong-curve are exhaustive coverage for this service.
 */
const realtime = { publishCacheInvalidate: vi.fn() } as unknown as RealtimeGateway;

// The service imports the realtime gateway, which loads `config/env.ts`;
// that exits the process on missing vars — set them, then load it.
let LabRegistryService: typeof import('./lab-registry.service.js').LabRegistryService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ LabRegistryService } = await import('./lab-registry.service.js'));
});

function stubDb(returnValue: { ok?: unknown[]; throws?: unknown }): Db {
  const returning = vi.fn(async () => {
    if ('throws' in returnValue) throw returnValue.throws;
    return returnValue.ok ?? [];
  });
  const values = vi.fn(() => ({ returning }));
  const insert = vi.fn(() => ({ values }));
  // select() chain is only used by `list()`; the register-spec doesn't
  // exercise it but the stub still needs to typecheck as `Db`.
  const orderBy = vi.fn(async () => returnValue.ok ?? []);
  const from = vi.fn(() => ({ orderBy }));
  const select = vi.fn(() => ({ from }));
  return { insert, select } as unknown as Db;
}

// Fresh P-256 PEM generated in the pem.spec — re-using here keeps the
// fixtures consistent.
const SAMPLE_P256_PEM = [
  '-----BEGIN PUBLIC KEY-----',
  'MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE5KSrYhps7w/CpzOFrB4i/a4K6X6M',
  '6FF/MzqFHFo5SCs5H6JsOjyPOsOIpLk7mqUmEbek+8bQig4/I0Wsm+foxg==',
  '-----END PUBLIC KEY-----',
  '',
].join('\n');

const SAMPLE_INPUT = {
  serial: 'DNR-LAB001',
  eui64: '0102030405060708',
  factoryPubkeyPem: SAMPLE_P256_PEM,
  pskJrcHex: 'a'.repeat(64),
  hwModel: 64,
} as const;

describe('LabRegistryService.register', () => {
  it('returns a NodeRegistryEntry on happy path (psk_jrc omitted)', async () => {
    const fakeRow = {
      serial: 'DNR-LAB001',
      eui64: Buffer.from('0102030405060708', 'hex'),
      factoryPubkey: Buffer.alloc(64, 0xaa),
      pskJrc: Buffer.alloc(32, 0xbb),
      hwModel: 64,
      longRdId: null,
      cloudOscoreSsn: 0,
      claimState: 'unclaimed' as const,
      claimStateChangedAt: new Date(),
      adminApproved: false,
      oscoreReplayHighWater: 0,
      oscoreReplayBitmap: Buffer.alloc(8),
      blockedReason: null,
      createdAt: new Date('2026-05-14T12:00:00Z'),
      updatedAt: new Date('2026-05-14T12:00:00Z'),
    };
    const svc = new LabRegistryService(stubDb({ ok: [fakeRow] }), realtime);
    const out = await svc.register(SAMPLE_INPUT);
    expect(out.serial).toBe('DNR-LAB001');
    expect(out.eui64).toBe('0102030405060708');
    expect(out.factoryPubkeyHex?.length).toBe(128);
    expect(out.claimState).toBe('unclaimed');
    expect(out.adminApproved).toBe(false);
    // Critical: psk_jrc must NEVER appear in the response shape.
    expect(out).not.toHaveProperty('pskJrc');
    expect(out).not.toHaveProperty('pskJrcHex');
  });

  it('registers without a factory key (the PSK join needs none)', async () => {
    const db = stubDb({ ok: [] });
    const svc = new LabRegistryService(db, realtime);
    const { factoryPubkeyPem: _omit, ...input } = SAMPLE_INPUT;
    await svc.register(input).catch(() => undefined); // the stub returns no row
    const values = (db.insert as unknown as ReturnType<typeof vi.fn>).mock.results[0]?.value
      .values as ReturnType<typeof vi.fn>;
    expect(values.mock.calls[0]?.[0]).toMatchObject({ factoryPubkey: null, serial: 'DNR-LAB001' });
  });

  it('maps a PG unique_violation (23505) to ConflictException', async () => {
    const pgErr = Object.assign(new Error('duplicate key value violates unique constraint'), {
      code: '23505',
    });
    const svc = new LabRegistryService(stubDb({ throws: pgErr }), realtime);
    await expect(svc.register(SAMPLE_INPUT)).rejects.toBeInstanceOf(ConflictException);
  });

  it('still maps to ConflictException when the pg error is wrapped (Drizzle)', async () => {
    // Drizzle bubbles the underlying pg error as `.cause` on a
    // DrizzleQueryError whose own `.code` is undefined. Make sure our
    // catch traverses the cause chain.
    const pgErr = Object.assign(new Error('duplicate key value violates unique constraint'), {
      code: '23505',
    });
    const wrapped = Object.assign(new Error('Failed query: insert into ...'), {
      name: 'DrizzleQueryError',
      cause: pgErr,
    });
    const svc = new LabRegistryService(stubDb({ throws: wrapped }), realtime);
    await expect(svc.register(SAMPLE_INPUT)).rejects.toBeInstanceOf(ConflictException);
  });

  it('passes non-PG errors through unchanged', async () => {
    const otherErr = new Error('connection refused');
    const svc = new LabRegistryService(stubDb({ throws: otherErr }), realtime);
    await expect(svc.register(SAMPLE_INPUT)).rejects.toThrow('connection refused');
  });

  it('throws BadRequestException for wrong-curve PEM (P-384)', async () => {
    // P-384 SPKI PEM — generated once + pinned. parsePemPublicKeyToRawXY
    // will reject before any SQL is attempted.
    const p384 = [
      '-----BEGIN PUBLIC KEY-----',
      'MHYwEAYHKoZIzj0CAQYFK4EEACIDYgAE+QGyVOyzMckgnu6yh1Wkr7C2cyZ4tw3i',
      'PJa2pOTfRzTcKsETB66Pm+xZBfqBwIqkmFkY6OW+JS2nDpHIeu0F3WLpEixsbiUm',
      'wqYR82MFmnZ5Z2c7QbDdj/3FrEcq2BJN',
      '-----END PUBLIC KEY-----',
      '',
    ].join('\n');
    const svc = new LabRegistryService(stubDb({ ok: [] }), realtime);
    await expect(svc.register({ ...SAMPLE_INPUT, factoryPubkeyPem: p384 })).rejects.toBeInstanceOf(
      BadRequestException,
    );
  });
});

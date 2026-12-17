// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { mkdtempSync, readdirSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Logger } from '@nestjs/common';
import { afterAll, beforeAll, describe, expect, it, vi } from 'vitest';
import type { RevokedCertificateRow } from '../db/schema/revoked-certificates.js';

const DAY_MS = 24 * 60 * 60 * 1000;

// `RevocationService` imports `config/env.ts`, which exits the process on
// missing vars — set them, then load it in `beforeAll`.
let RevocationService: typeof import('./revocation.service.js').RevocationService;
let env: typeof import('../config/env.js').env;
let dir: string;

beforeAll(async () => {
  dir = mkdtempSync(join(tmpdir(), 'onrp-crl-'));
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ env } = await import('../config/env.js'));
  ({ RevocationService } = await import('./revocation.service.js'));
});

afterAll(() => rmSync(dir, { recursive: true, force: true }));

// The service with a table in memory, a signer that names the serials it
// was handed, and what it audited and whose session it ended.
function service(rows: RevokedCertificateRow[] = []) {
  const audited: Array<{ event: string; detail?: Record<string, unknown> }> = [];
  const ended: string[] = [];
  const db = {
    insert: () => ({
      values: (v: Omit<RevokedCertificateRow, 'revokedAt'>) => ({
        onConflictDoNothing: async () => {
          if (!rows.some((r) => r.serial === v.serial)) rows.push({ ...v, revokedAt: new Date() });
        },
      }),
    }),
    select: () => ({ from: () => ({ orderBy: async () => [...rows] }) }),
    // The one delete there is: the expired ones.
    delete: () => ({
      where: async () => {
        const kept = rows.filter((r) => r.expiresAt.getTime() >= Date.now());
        rows.splice(0, rows.length, ...kept);
      },
    }),
  };
  const pki = {
    crlPem: async (list: readonly { serial: string }[]) =>
      `LIST ${list.map((r) => r.serial).join(',')}\n`,
  };
  const audit = { record: async (a: (typeof audited)[number]) => void audited.push(a) };
  const sessions = { end: (code: string) => void ended.push(code) };
  const svc = new RevocationService(db as never, pki as never, audit as never, sessions as never);
  return { svc, rows, audited, ended };
}

const gateway = {
  id: '7a1e59c6-a5ee-41f5-a950-cd6678471596',
  code: 'GW-07',
  certSerial: '2b36378e6191a165',
  certFingerprint: 'ab'.repeat(32),
  certExpiresAt: new Date(Date.now() + 200 * DAY_MS),
};

describe('revoking a gateway certificate', () => {
  it('lists it, writes the list for the broker, ends the session, audits it', async () => {
    env.MQTT_CRL_PATH = join(dir, 'crl.pem');
    const { svc, rows, audited, ended } = service();
    await svc.revoke(gateway, 'released');

    expect(rows).toMatchObject([
      {
        serial: '2b36378e6191a165',
        gatewayCode: 'GW-07',
        reason: 'released',
        expiresAt: gateway.certExpiresAt,
      },
    ]);
    expect(readFileSync(join(dir, 'crl.pem'), 'utf8')).toBe('LIST 2b36378e6191a165\n');
    // Renamed into place: nothing else is left beside it.
    expect(readdirSync(dir)).toEqual(['crl.pem']);
    expect(await svc.crlPem()).toBe('LIST 2b36378e6191a165\n');
    expect(ended).toEqual(['GW-07']);
    expect(audited).toMatchObject([
      {
        gatewayId: gateway.id,
        event: 'revoked',
        certFp: gateway.certFingerprint,
        detail: { code: 'GW-07', reason: 'released', serial: '2b36378e6191a165' },
      },
    ]);
  });

  it('does nothing for a gateway without a certificate', async () => {
    const { svc, rows, audited, ended } = service();
    await svc.revoke({ ...gateway, certSerial: null }, 'replaced');
    expect([rows, audited, ended]).toEqual([[], [], []]);
  });

  it('drops the expired ones at start and writes the list anew', async () => {
    env.MQTT_CRL_PATH = join(dir, 'crl.pem');
    const row = (serial: string, days: number): RevokedCertificateRow => ({
      serial,
      gatewayCode: 'GW-07',
      reason: 'renewed',
      revokedAt: new Date(Date.now() - 300 * DAY_MS),
      expiresAt: new Date(Date.now() + days * DAY_MS),
    });
    const { svc, rows } = service([row('0a', -1), row('0b', 30)]);
    await svc.onApplicationBootstrap();
    svc.onModuleDestroy();
    expect(rows.map((r) => r.serial)).toEqual(['0b']);
    expect(readFileSync(join(dir, 'crl.pem'), 'utf8')).toBe('LIST 0b\n');
  });

  it('warns once where it cannot write the file, and still has the list', async () => {
    env.MQTT_CRL_PATH = join(dir, 'no-such-folder', 'crl.pem');
    const warn = vi.spyOn(Logger.prototype, 'warn').mockImplementation(() => undefined);
    const { svc, ended } = service();
    await svc.revoke(gateway, 'replaced');
    await svc.revoke({ ...gateway, certSerial: '0c' }, 'renewed');
    expect(warn).toHaveBeenCalledTimes(1);
    expect(await svc.crlPem()).toBe('LIST 2b36378e6191a165,0c\n');
    expect(ended).toEqual(['GW-07', 'GW-07']);
    warn.mockRestore();
  });
});

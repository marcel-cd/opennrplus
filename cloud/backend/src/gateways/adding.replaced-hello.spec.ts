// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// First: @peculiar/x509 needs the reflect polyfill when it loads.
import 'reflect-metadata';
import { randomUUID, webcrypto } from 'node:crypto';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import * as x509 from '@peculiar/x509';
import { getTableColumns, getTableName, type SQL, type Table } from 'drizzle-orm';
import { PgDialect } from 'drizzle-orm/pg-core';
import { afterAll, beforeAll, describe, expect, it } from 'vitest';
import { gatewayRequests } from '../db/schema/gateway-adding.js';
import { gateways } from '../db/schema/gateways.js';
import type { HelloInput } from './adding.hello.js';
import { replacedProofMessage } from './adding.replaced.js';

// GatewayAddingService's hello and its Add of a new board, with the
// database in memory and the real issuing CA of the test (PkiService).

const ALG = { name: 'ECDSA', namedCurve: 'P-256', hash: 'SHA-256' };
const NET = 0x5c3a91e7; // the network the old board ran and the new one takes
const FRESH = 0x0badcafe; // the one the old board makes after it dropped it
const OLD = '6a480a9b-986a-4213-b63d-c95fadb0957b';
const NONCE = new Uint8Array(16).fill(0xa5); // a hello's random octets
const NONCE2 = new Uint8Array(16).fill(0x5a); // the next hello's

let dir: string;
let caKeys: webcrypto.CryptoKeyPair;
let pki: import('./pki.service.js').PkiService;
let Service: typeof import('./adding.service.js').GatewayAddingService;

beforeAll(async () => {
  x509.cryptoProvider.set(webcrypto as unknown as webcrypto.Crypto);
  caKeys = await webcrypto.subtle.generateKey(ALG, true, ['sign', 'verify']);
  const ca = await x509.X509CertificateGenerator.createSelfSigned({
    name: 'CN=Test IoT Issuing CA',
    keys: caKeys,
    signingAlgorithm: ALG,
    extensions: [new x509.BasicConstraintsExtension(true, 0, true)],
  });
  const key = await webcrypto.subtle.exportKey('pkcs8', caKeys.privateKey);
  dir = mkdtempSync(join(tmpdir(), 'onrp-replaced-hello-'));
  writeFileSync(join(dir, 'iot.pem'), ca.toString('pem'));
  writeFileSync(join(dir, 'iot-key.pem'), x509.PemConverter.encode(key, 'PRIVATE KEY'));
  process.env.IOT_CA_CERT_PATH = join(dir, 'iot.pem');
  process.env.IOT_CA_KEY_PATH = join(dir, 'iot-key.pem');
  process.env.IOT_CA_CHAIN_PATH = join(dir, 'iot.pem');
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  const { PkiService } = await import('./pki.service.js');
  pki = new PkiService();
  await pki.onModuleInit();
  ({ GatewayAddingService: Service } = await import('./adding.service.js'));
});

afterAll(() => rmSync(dir, { recursive: true, force: true }));

type Row = Record<string, unknown>;
const dialect = new PgDialect();

/** Whether a row passes a `where` of `=`, `<`, `>` on columns joined by `and`: what the service asks. */
function matches(table: Table, where: SQL | undefined, row: Row): boolean {
  if (!where) return true;
  const { sql, params } = dialect.sqlToQuery(where);
  const keys = new Map(Object.entries(getTableColumns(table)).map(([k, c]) => [c.name, k]));
  return sql
    .replace(/^\((.*)\)$/, '$1')
    .split(' and ')
    .every((part) => {
      const m = /^"\w+"\."(\w+)" ([=<>]) \$(\d+)$/.exec(part);
      if (!m) throw new Error(`the test's database does not read: ${part}`);
      const v = row[keys.get(m[1] ?? '') ?? ''];
      const p = params[Number(m[3]) - 1];
      if (m[2] === '=') return v === p;
      const [a, b] = [(v as Date).getTime(), new Date(p as string).getTime()];
      return m[2] === '<' ? a < b : a > b;
    });
}

/**
 * The tables in memory, and every update with its `where` as SQL. A query
 * runs once, when it is built: awaited, or its `limit` / `returning` taken.
 */
function memoryDb(tables: Map<Table, Row[]>) {
  const updates: Array<{ table: string; set: Row; sql: string; params: unknown[] }> = [];
  const rows = (t: Table) => tables.get(t) ?? (tables.set(t, []).get(t) as Row[]);
  const query = <T extends object>(run: () => Row[], more: (p: Promise<Row[]>) => T) => {
    const p = Promise.resolve().then(run);
    return Object.assign(p, more(p));
  };
  const db = {
    select: () => ({
      from: (t: Table) =>
        query(
          () => [...rows(t)],
          () => ({
            where: (c?: SQL) =>
              query(
                () => rows(t).filter((r) => matches(t, c, r)),
                (p) => ({ limit: async (n: number) => (await p).slice(0, n) }),
              ),
          }),
        ),
    }),
    update: (t: Table) => ({
      set: (set: Row) => ({
        where: (c?: SQL) =>
          query(
            () => {
              const hit = rows(t).filter((r) => matches(t, c, r));
              for (const r of hit) Object.assign(r, set);
              updates.push({ table: getTableName(t), set, ...dialect.sqlToQuery(c as SQL) });
              return hit;
            },
            (p) => ({ returning: () => p }),
          ),
      }),
    }),
    insert: (t: Table) => ({
      values: (v: Row) => ({
        returning: async () => {
          const r = { id: randomUUID(), state: 'pending', gatewayId: null, ...v };
          Object.assign(r, { replacedNetworkId: null, decidedAt: null, firstSeenAt: new Date() });
          rows(t).push(r);
          return [r];
        },
      }),
    }),
    delete: (t: Table) => ({
      where: async (c?: SQL) => {
        tables.set(
          t,
          rows(t).filter((r) => !matches(t, c, r)),
        );
      },
    }),
  };
  return { db, rows, updates };
}

/** A board: its key's certificate request and fingerprint. */
async function board() {
  const keys = await webcrypto.subtle.generateKey(ALG, true, ['sign', 'verify']);
  const csr = await x509.Pkcs10CertificateRequestGenerator.create({
    name: 'CN=gateway',
    keys,
    signingAlgorithm: ALG,
  });
  const csrDer = new Uint8Array(csr.rawData);
  return { csrDer, fp: await pki.keyFingerprint(csrDer) };
}

/**
 * GW-01 on its old board, which runs the network (the owner); the new
 * board waits to be added, without nodes. ownerId null: no owner.
 */
async function setup(ownerId: string | null = OLD) {
  const [oldBoard, newBoard] = [await board(), await board()];
  const cert = await pki.signAs('GW-01', oldBoard.csrDer);
  const now = new Date();
  const request = (b: typeof oldBoard, over: Row): Row => ({
    id: randomUUID(),
    fingerprint: b.fp,
    csrDer: Buffer.from(b.csrDer),
    remoteIp: '192.168.1.50',
    cloudAddress: '192.168.1.10:3000',
    firstSeenAt: now,
    lastSeenAt: now,
    decidedAt: null,
    replacedNetworkId: null,
    ...over,
  });
  const oldReq = request(oldBoard, { state: 'added', gatewayId: OLD, networkId: NET });
  const newReq = request(newBoard, { state: 'pending', gatewayId: null, networkId: 0x11223344 });
  const gw = { id: OLD, code: 'GW-01', certPem: cert.certPem, certExpiresAt: cert.validUntil };
  const mem = memoryDb(
    new Map<Table, Row[]>([
      [gatewayRequests, [oldReq, newReq]],
      [gateways, [{ ...gw, lanAddress: null, hwModel: 1 }]],
    ]),
  );
  const net = { ownerGatewayId: ownerId, networkId: NET };
  const svc = new Service(
    mem.db as never,
    pki,
    {
      get: async (id: string) => mem.rows(gateways).find((g) => g.id === id),
      announce() {},
      bring: async () => {},
    } as never,
    { record: async () => {} } as never,
    { take: async () => null } as never,
    { revoke: async () => {} } as never,
    { current: async (g: unknown) => g } as never,
    { ensureRow: async () => net, takeOwner: async () => {}, restoreTo: async () => {} } as never,
    { clearNetworkState() {} } as never,
  );
  Object.assign(svc, { log: { log() {}, warn() {} } });
  const hello = (
    b: typeof oldBoard,
    networkId: number,
    remoteIp = '192.168.1.50',
    nonce: Uint8Array = NONCE,
  ) =>
    svc.hello({
      csrDer: b.csrDer,
      hwModel: 1,
      firmware: '1.0.0',
      pairingCode: '',
      networkId,
      networkNodes: 3,
      nonce,
      remoteIp,
      direct: true,
      cloudAddress: '192.168.1.10:3000',
    } satisfies HelloInput);
  return { svc, mem, oldBoard, newBoard, oldReq, newReq, hello };
}

describe("a gateway's hello", () => {
  it('ordinary ones as before: added, pending, refused from outside the LAN', async () => {
    const t = await setup();
    expect((await t.hello(t.oldBoard, NET)).state).toBe('added');
    expect((await t.hello(t.newBoard, 0x11223344)).state).toBe('pending');
    const stranger = await board();
    expect((await t.hello(stranger, 0x22334455)).state).toBe('pending');
    expect(t.mem.rows(gatewayRequests)).toHaveLength(3);
    expect((await t.hello(await board(), 0x22334455, '203.0.113.9')).state).toBe('refused');
  });
});

describe("a new board in an old one's place", () => {
  it("marks the old board's request replaced, with the network the new board restores", async () => {
    const t = await setup();
    await t.svc.add(t.newReq.id as string, { replacesId: OLD }, 'operator');
    expect(t.oldReq).toMatchObject({ state: 'replaced', gatewayId: null, replacedNetworkId: NET });
    expect(t.newReq).toMatchObject({ state: 'added', gatewayId: OLD });
    const marked = t.mem.updates.find((u) => u.set.state === 'replaced');
    expect(marked).toMatchObject({ table: 'gateway_requests', params: [OLD] });
    expect(marked?.sql).toBe('"gateway_requests"."gateway_id" = $1');
    // Not among the found.
    expect(await t.svc.found()).toEqual([]);
  });

  it('answers the old board REPLACED while it names that network, with a proof of the CA', async () => {
    const t = await setup();
    await t.svc.add(t.newReq.id as string, { replacesId: OLD }, 'operator');
    const r = await t.hello(t.oldBoard, NET);
    if (r.state !== 'replaced') throw new Error(`answered ${r.state}`);
    expect(r.proof).toHaveLength(64);
    const ok = (proof: Uint8Array, fp: string, nid: number, nonce = NONCE) =>
      webcrypto.subtle.verify(
        { name: 'ECDSA', hash: 'SHA-256' },
        caKeys.publicKey,
        new Uint8Array(proof),
        replacedProofMessage(fp, nid, nonce),
      );
    expect(await ok(r.proof, t.oldBoard.fp, NET)).toBe(true);
    expect(await ok(r.proof, t.newBoard.fp, NET)).toBe(false);
    expect(await ok(r.proof, t.oldBoard.fp, FRESH)).toBe(false);
    // The next hello has another nonce: the saved proof is none for it.
    expect(await ok(r.proof, t.oldBoard.fp, NET, NONCE2)).toBe(false);
    // From anywhere: the proof is no secret, and only this hello takes it.
    const next = await t.hello(t.oldBoard, NET, '203.0.113.9', NONCE2);
    if (next.state !== 'replaced') throw new Error(`answered ${next.state}`);
    expect(await ok(next.proof, t.oldBoard.fp, NET, NONCE2)).toBe(true);
    expect(t.oldReq.state).toBe('replaced');
  });

  it('a hello without a nonce (a firmware from before) waits: no proof, nothing changes', async () => {
    const t = await setup();
    await t.svc.add(t.newReq.id as string, { replacesId: OLD }, 'operator');
    expect((await t.hello(t.oldBoard, NET, '192.168.1.50', new Uint8Array(0))).state).toBe(
      'pending',
    );
    expect(t.oldReq).toMatchObject({ state: 'replaced', replacedNetworkId: NET });
  });

  it('finds the old board again once it says hello with a network of its own', async () => {
    const t = await setup();
    await t.svc.add(t.newReq.id as string, { replacesId: OLD }, 'operator');
    expect((await t.hello(t.oldBoard, FRESH)).state).toBe('pending');
    expect(t.oldReq).toMatchObject({ state: 'pending', replacedNetworkId: null, networkId: FRESH });
    const found = await t.svc.found();
    expect(found.map((f) => f.networkId)).toEqual([FRESH]);
    // ... and is not told it was replaced any more.
    expect((await t.hello(t.oldBoard, NET)).state).toBe('pending');
  });

  it('without an owner the new board brings its network: that one is what counts', async () => {
    const t = await setup(null);
    await t.svc.add(t.newReq.id as string, { replacesId: OLD }, 'operator');
    expect(t.oldReq).toMatchObject({ state: 'replaced', replacedNetworkId: 0x11223344 });
    expect((await t.hello(t.oldBoard, NET)).state).toBe('pending');
  });
});

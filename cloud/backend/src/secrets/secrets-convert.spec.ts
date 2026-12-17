// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';
import { describe, expect, it } from 'vitest';
import type { Db } from '../db/client.js';
import { network } from '../db/schema/network.js';
import { openRecord, sealRecord } from './join-record-secret.js';
import { openNetwork, sealNetwork } from './network-secrets.js';
import { SecretBox } from './secret-box.js';
import { countUnopened, encryptPlain } from './secrets-convert.js';

const box = new SecretBox(randomBytes(32));
const ROW_ID = '7a1e59c6-a5ee-41f5-a950-cd6678471596';
const keys = {
  macIntegrityKey: randomBytes(16),
  macCipherKey: randomBytes(16),
  otherIntegrityKey: null,
  otherCipherKey: null,
  joinKey: randomBytes(32),
};
const EUI_A = Buffer.from('128567378726f2b2', 'hex');
const EUI_B = Buffer.from('622f1e4e1e45a506', 'hex');
const RECORD_A = randomBytes(89);
const RECORD_B = randomBytes(128);

type Row = Record<string, unknown> & { secretsVersion: number };

/**
 * A database of two tables. The statements' conditions are not read: a
 * locked select (`for update`) gets the plain rows, as the conversion asks;
 * a plain select the encrypted ones, as the count asks. Each update goes to
 * the row the locked select gave in that place.
 */
function fakeDb(tables: { network: Row[]; records: Row[] }) {
  const rowsOf = (t: unknown) => (t === network ? tables.network : tables.records);
  const plainOf = (t: unknown) =>
    rowsOf(t).filter((r) => r.secretsVersion === 0 && (t === network || r.joinRecord != null));
  const select = () => ({
    from: (t: unknown) => ({
      where: () => {
        const sealedRows = rowsOf(t).filter((r) => r.secretsVersion !== 0);
        return Object.assign(Promise.resolve(sealedRows), {
          for: async () => [...plainOf(t)],
        });
      },
    }),
  });
  const pending = new Map<unknown, Row[]>();
  const update = (t: unknown) => ({
    set: (v: Record<string, unknown>) => ({
      where: async () => {
        if (!pending.has(t)) pending.set(t, plainOf(t));
        const row = pending.get(t)!.shift();
        if (row) Object.assign(row, v);
      },
    }),
  });
  const tx = { select, update };
  return { select, transaction: async (fn: (t: typeof tx) => unknown) => fn(tx) } as unknown as Db;
}

describe('the plain secrets of rows written before, encrypted at the start', () => {
  it('encrypts the network row and every join record, counts them; they open as before', async () => {
    const net: Row = { id: ROW_ID, secretsVersion: 0, ...keys };
    const a: Row = { eui64: EUI_A, joinRecord: RECORD_A, secretsVersion: 0 };
    const b: Row = { eui64: EUI_B, joinRecord: RECORD_B, secretsVersion: 0 };
    const empty: Row = { eui64: randomBytes(8), joinRecord: null, secretsVersion: 0 };
    const db = fakeDb({ network: [net], records: [a, b, empty] });

    expect(await encryptPlain(db, box)).toEqual({ network: 1, records: 2 });
    expect(net.secretsVersion).toBe(1);
    expect(Buffer.from(net.macCipherKey as Buffer).equals(keys.macCipherKey)).toBe(false);
    const opened = openNetwork(box, net as never);
    expect(Buffer.from(opened.macIntegrityKey!).equals(keys.macIntegrityKey)).toBe(true);
    expect(Buffer.from(opened.joinKey!).equals(keys.joinKey)).toBe(true);
    expect(opened.otherIntegrityKey).toBeNull();
    expect(openRecord(box, EUI_A, a as never)?.equals(RECORD_A)).toBe(true);
    expect(openRecord(box, EUI_B, b as never)?.equals(RECORD_B)).toBe(true);
    // A row without a record is left as it is.
    expect(empty.secretsVersion).toBe(0);

    // Once: the next start finds nothing plain.
    expect(await encryptPlain(db, box)).toEqual({ network: 0, records: 0 });
    expect(await countUnopened(db, box)).toBe(0);
  });

  it('counts the secrets that do not open with this key', async () => {
    const other = new SecretBox(randomBytes(32));
    const net: Row = { id: ROW_ID, ...sealNetwork(other, ROW_ID, keys) };
    const a: Row = { eui64: EUI_A, ...sealRecord(other, EUI_A, RECORD_A) };
    const b: Row = { eui64: EUI_B, ...sealRecord(box, EUI_B, RECORD_B) };
    const db = fakeDb({ network: [net], records: [a, b] });
    // The network's three keys and one record.
    expect(await countUnopened(db, box)).toBe(4);
    expect(await encryptPlain(db, box)).toEqual({ network: 0, records: 0 });
  });
});

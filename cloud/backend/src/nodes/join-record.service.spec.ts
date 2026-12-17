// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { JoinNodeUplink } from '@opennrplus/shared';
import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { NodeRegistryRow } from '../db/schema/node-registry.js';
import type { GatewayAuditService } from '../gateways/audit.service.js';
import type { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { openRecord, sealRecord } from '../secrets/join-record-secret.js';
import { SecretBox } from '../secrets/secret-box.js';

// The service imports the publisher, which loads `config/env.ts`; that
// exits the process on missing vars — set them, then load it.
let JoinRecordService: typeof import('./join-record.service.js').JoinRecordService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ JoinRecordService } = await import('./join-record.service.js'));
});

const EUI = '128567378726f2b2';
const RECORD = Buffer.alloc(96, 0x5a);
const NEWER = Buffer.alloc(96, 0x6b);
const KEY = Buffer.alloc(64, 0xab);
const GW2 = { id: '7a1e59c6-a5ee-41f5-a950-cd6678471596', code: 'GW-02' };
const box = new SecretBox(Buffer.alloc(32, 0x3c));

/** A joined node whose record GW-01 holds, kept encrypted. */
const joined = {
  eui64: Buffer.from(EUI, 'hex'),
  claimState: 'committed',
  publicKey: KEY,
  longRdId: 0x0102,
  hwModel: 64,
  ...sealRecord(box, Buffer.from(EUI, 'hex'), RECORD),
  joinRecordGateway: 'GW-01',
} as unknown as NodeRegistryRow;

/** The record an update wrote, opened; null if it wrote none that opens. */
function kept(update: Record<string, unknown> | undefined): Buffer | null {
  return update ? openRecord(box, Buffer.from(EUI, 'hex'), update as never) : null;
}

function report(change: JoinNodeUplink['change'], record?: Buffer, longRdId = 0x0102) {
  return {
    ts: new Date(),
    change,
    eui64Hex: EUI,
    longRdId,
    hwModel: 64,
    keyIndex: 0,
    ...(record ? { joinRecordHex: record.toString('hex') } : {}),
  } satisfies JoinNodeUplink;
}

/** What the service wrote, sent and audited; the update fails when `fails` is given. */
function harness(fails?: Error) {
  const updates: Record<string, unknown>[] = [];
  const db = {
    update: () => ({
      set: (v: Record<string, unknown>) => ({
        where: async () => {
          if (fails) throw fails;
          updates.push(v);
        },
      }),
    }),
  } as unknown as Db;
  const publisher = { publishNodeRecord: vi.fn() };
  const audit = { record: vi.fn(async (_entry: { detail?: Record<string, unknown> }) => {}) };
  const svc = new JoinRecordService(
    db,
    publisher as unknown as MqttPublisherService,
    audit as unknown as GatewayAuditService,
    box,
  );
  const logged: string[] = [];
  const note = (m: string) => logged.push(m);
  Object.assign(svc, { log: { log: note, warn: note, error: note, debug: note } });
  return { svc, updates, publisher, audit, logged };
}

describe('JoinRecordService.reported: a gateway reports a record', () => {
  it('keeps the record of a new join, the reporting gateway holds it', async () => {
    const { svc, updates } = harness();
    await svc.reported('GW-02', report('admitted', NEWER), joined);
    expect(updates).toHaveLength(1);
    expect(updates[0]).toMatchObject({ joinRecordGateway: 'GW-02', secretsVersion: 1 });
    expect(kept(updates[0])).toEqual(NEWER);
    expect(Buffer.from(updates[0]!.joinRecord as Buffer).includes(NEWER.subarray(0, 16))).toBe(
      false,
    );
    expect(updates[0]!.joinRecordAt).toBeInstanceOf(Date);
  });

  it('keeps the first record of a node the cloud has none of', async () => {
    const { svc, updates } = harness();
    await svc.reported('GW-02', report('sync', RECORD), undefined);
    expect(updates[0]).toMatchObject({ joinRecordGateway: 'GW-02' });
    expect(kept(updates[0])).toEqual(RECORD);
  });

  it('keeps the holder’s newer record', async () => {
    const { svc, updates } = harness();
    await svc.reported('GW-01', report('record', NEWER), joined);
    expect(updates[0]).toMatchObject({ joinRecordGateway: 'GW-01' });
    expect(kept(updates[0])).toEqual(NEWER);
  });

  it('leaves another gateway’s copy aside: a sync is not an answer of the node', async () => {
    const { svc, updates } = harness();
    await svc.reported('GW-02', report('sync', NEWER), joined);
    expect(updates).toHaveLength(0);
  });

  it('takes the record of an update the node answered, from any gateway', async () => {
    for (const change of ['keys', 'record'] as const) {
      const { svc, updates } = harness();
      await svc.reported('GW-02', report(change, NEWER), joined);
      expect(updates).toHaveLength(1);
    }
  });

  it('writes nothing for a report without a record, or with the one it has', async () => {
    const { svc, updates } = harness();
    await svc.reported('GW-01', report('rejoined'), joined);
    await svc.reported('GW-01', report('sync', RECORD), joined);
    // Kept plain before the records were encrypted: the same one as well.
    const before = { ...joined, joinRecord: RECORD, secretsVersion: 0 };
    await svc.reported('GW-01', report('sync', RECORD), before);
    expect(updates).toHaveLength(0);
  });

  it('a record under another key counts as none: another gateway’s sync replaces it', async () => {
    const { svc, updates } = harness();
    const other = sealRecord(new SecretBox(Buffer.alloc(32, 0x99)), joined.eui64, RECORD);
    await svc.reported('GW-02', report('sync', NEWER), { ...joined, ...other });
    expect(kept(updates[0])).toEqual(NEWER);
  });

  it('logs neither the record nor the statement when the database fails', async () => {
    // What Drizzle throws: the statement and its parameters in the message.
    const failed = Object.assign(
      new Error(`Failed query: update "node_registry" set …\nparams: ${NEWER.toString('hex')}`),
      { cause: Object.assign(new Error('connection terminated'), { code: '57P01' }) },
    );
    const { svc, logged } = harness(failed);
    await expect(svc.reported('GW-01', report('record', NEWER), joined)).resolves.toBeUndefined();
    expect(logged.join('\n')).toContain('57P01: connection terminated');
    expect(logged.join('\n')).not.toContain(NEWER.toString('hex'));
    expect(logged.join('\n')).not.toContain('params');
  });
});

describe('JoinRecordService.need: a gateway asks for a record', () => {
  it('gives it to the asking gateway, which holds it from then on, audited', async () => {
    const { svc, updates, publisher, audit, logged } = harness();
    await svc.need(GW2, report('need'), joined);
    expect(publisher.publishNodeRecord).toHaveBeenCalledWith('GW-02', {
      eui64Hex: EUI,
      joinRecord: RECORD,
      publicKey: KEY,
      longRdId: 0x0102,
      hwModel: 64,
    });
    expect(updates).toEqual([{ joinRecordGateway: 'GW-02' }]);
    expect(audit.record).toHaveBeenCalledWith({
      gatewayId: GW2.id,
      event: 'node_record_given',
      detail: { eui64: EUI, from: 'GW-01', to: 'GW-02' },
    });
    // Neither the audit nor a log line carries the record.
    const told = JSON.stringify(audit.record.mock.calls) + logged.join('\n');
    expect(told).not.toContain(RECORD.toString('hex'));
    expect(told).not.toContain(RECORD.toString('base64'));
  });

  it('audits a record whose holder is gone too (a gateway released or replaced)', async () => {
    const { svc, audit } = harness();
    await svc.need(GW2, report('need'), { ...joined, joinRecordGateway: null });
    expect(audit.record.mock.calls[0]?.[0].detail).toEqual({ eui64: EUI, from: null, to: 'GW-02' });
  });

  it('gives the holder its own record again without an audit entry', async () => {
    const { svc, updates, publisher, audit } = harness();
    await svc.need({ id: GW2.id, code: 'GW-01' }, report('need', undefined, 0), joined);
    expect(publisher.publishNodeRecord).toHaveBeenCalledTimes(1);
    expect(updates).toHaveLength(0);
    expect(audit.record).not.toHaveBeenCalled();
  });

  it('says so when the cloud has no record of a joined node', async () => {
    const { svc, updates, publisher, audit } = harness();
    await svc.need(GW2, report('need'), { ...joined, joinRecord: null, joinRecordGateway: null });
    expect(publisher.publishNodeRecord).toHaveBeenCalledWith('GW-02', {
      eui64Hex: EUI,
      none: true,
    });
    expect(updates).toHaveLength(0);
    expect(audit.record).not.toHaveBeenCalled();
  });

  it('gives a record kept plain before as it is; one under another key is none', async () => {
    const { svc, publisher } = harness();
    const own = { id: GW2.id, code: 'GW-01' };
    await svc.need(own, report('need'), { ...joined, joinRecord: RECORD, secretsVersion: 0 });
    expect(publisher.publishNodeRecord.mock.calls[0]?.[1]).toMatchObject({ joinRecord: RECORD });
    const other = sealRecord(new SecretBox(Buffer.alloc(32, 0x99)), joined.eui64, RECORD);
    await svc.need(GW2, report('need'), { ...joined, ...other });
    expect(publisher.publishNodeRecord).toHaveBeenLastCalledWith('GW-02', {
      eui64Hex: EUI,
      none: true,
    });
  });

  it('does not answer for an unknown node, one not joined, another Long RD ID', async () => {
    const { svc, updates, publisher, audit, logged } = harness();
    await svc.need(GW2, report('need'), undefined);
    await svc.need({ ...GW2, code: 'GW-03' }, report('need'), {
      ...joined,
      claimState: 'unclaimed',
    });
    await svc.need({ ...GW2, code: 'GW-04' }, report('need', undefined, 0x0199), joined);
    expect(publisher.publishNodeRecord).not.toHaveBeenCalled();
    expect(updates).toHaveLength(0);
    expect(audit.record).not.toHaveBeenCalled();
    expect(logged).toHaveLength(3);
  });

  it('answers a gateway once a minute per node', async () => {
    vi.useFakeTimers();
    try {
      const { svc, publisher } = harness();
      const own = { id: GW2.id, code: 'GW-01' };
      await svc.need(own, report('need'), joined);
      await svc.need(own, report('need'), joined);
      expect(publisher.publishNodeRecord).toHaveBeenCalledTimes(1);
      // Another gateway is not held back by it.
      await svc.need(GW2, report('need'), joined);
      expect(publisher.publishNodeRecord).toHaveBeenCalledTimes(2);
      vi.advanceTimersByTime(60_000);
      await svc.need(own, report('need'), joined);
      expect(publisher.publishNodeRecord).toHaveBeenCalledTimes(3);
    } finally {
      vi.useRealTimers();
    }
  });
});

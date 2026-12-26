// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { SQL, Table } from 'drizzle-orm';
import { PgDialect } from 'drizzle-orm/pg-core';
import { describe, expect, it, vi } from 'vitest';
import { devices } from '../db/schema/devices.js';
import { firmwareImages } from '../db/schema/firmware-images.js';
import { gateways } from '../db/schema/gateways.js';
import { type UpdateControlRow, updateControl } from '../db/schema/update-control.js';
import { FirmwareService } from './firmware.service.js';
import { UpdateService } from './update.service.js';
import { UpdateControlService } from './update-control.service.js';
import { keptBecause, offersFile } from './update-in-effect.js';
import { BRING, INSTALL, NONE } from './update-queue.js';

// Deleting an update file, and a network whose update lost its file: the
// services as they are, the database and the broker in memory.

// These read the environment at import; the tests need none of them.
vi.mock('../db/db.module.js', () => ({ DB: Symbol('DB') }));
vi.mock('../ingress/mqtt-publisher.service.js', () => ({ MqttPublisherService: class {} }));
vi.mock('../realtime/realtime.gateway.js', () => ({ RealtimeGateway: class {} }));
vi.mock('../gateways/gateways.service.js', () => ({ GatewaysService: class {} }));

type Row = Record<string, unknown>;
const dialect = new PgDialect();
const file = (id: string, version: string, imageId: number): Row => {
  return { id, hwModel: 64, version, imageId, size: 124, data: Buffer.from(id) };
};
const control = (over: Partial<UpdateControlRow>): UpdateControlRow => ({
  id: 1,
  firmwareId: 'old',
  processId: 7,
  action: INSTALL,
  queue: [],
  autoInstall: true,
  updatedAt: new Date(0),
  ...over,
});

function setup(row: UpdateControlRow | null) {
  const tables = new Map<Table, Row[]>([
    [updateControl, row ? [{ ...row }] : []],
    [firmwareImages, [file('old', '0.1.0', 1), file('new', '0.2.0', 2), file('next', '0.1.0', 3)]],
    [gateways, [{ id: 'g1', code: 'GW-01' }]],
    [devices, [{ id: 'n', name: 'n', code: 'n', hwModel: 64, firmware: '0.1.0' }]],
  ]);
  const rows = (t: Table) => tables.get(t) ?? [];
  // The files are asked for by their IDs; of every other table all rows are meant.
  const hit = (t: Table, c?: SQL) => {
    if (t !== firmwareImages || !c) return rows(t);
    const ids = dialect.sqlToQuery(c).params;
    return rows(t).filter((r) => ids.includes(r.id));
  };
  const none = { orderBy: () => ({ limit: async () => [] }) };
  const db = {
    select: () => ({
      from: (t: Table) =>
        Object.assign(Promise.resolve(rows(t)), {
          where: (c?: SQL) => Object.assign(Promise.resolve(hit(t, c)), none),
          leftJoin: async () => rows(t).map((d) => ({ d, u: null })),
        }),
    }),
    insert: (t: Table) => ({
      values: (v: Row) => ({
        onConflictDoUpdate: () => ({
          returning: async () => {
            tables.set(t, [v]);
            return [v];
          },
        }),
      }),
    }),
    delete: (t: Table) => ({
      where: (c: SQL) => ({
        returning: async () => {
          const gone = hit(t, c);
          tables.set(
            t,
            rows(t).filter((r) => !gone.includes(r)),
          );
          return gone;
        },
      }),
    }),
  };
  const told: Array<{ code: string } & Row> = [];
  const sent: string[] = [];
  const publisher = {
    publishUpdateControl: (code: string, c: Row) => told.push({ code, ...c }),
    publishUpdateFile: (code: string) => sent.push(code),
  };
  const calm = { publishCacheInvalidate() {}, addLifecycleListener() {} };
  const ctl = new UpdateControlService(db as never, publisher as never, calm as never);
  Object.assign(ctl, { log: { log() {}, warn() {} } });
  const firmware = new FirmwareService(db as never, ctl);
  const updates = new UpdateService(db as never, ctl, calm as never, null as never);
  return {
    ctl,
    firmware,
    updates,
    told,
    sent,
    files: () => rows(firmwareImages).map((f) => f.id),
    row: () => rows(updateControl)[0] as unknown as UpdateControlRow,
  };
}

const lost = { firmwareId: null };

describe('an update file that is needed is not deleted', () => {
  it.each([
    ['the one brought to the nodes', control({ action: BRING }), 'old', /stop the update first/],
    ['the one installed, in effect', control({}), 'old', /stop the update first/],
    ['one that waits for its turn', control({ queue: ['next'] }), 'next', /waits for its turn/],
  ])('%s: refused, and still there', async (_what, row, id, why) => {
    const t = setup(row);
    const err = await t.firmware.remove(id).catch((e) => e);
    expect(err.getStatus()).toBe(409);
    expect(err.message).toMatch(why);
    expect(t.files()).toContain(id);
    expect(t.row()).toMatchObject({ firmwareId: 'old', action: row.action });
  });

  it('every other one is: no update yet, a stopped one, a file the update does not use', async () => {
    for (const [row, id] of [
      [null, 'old'],
      [control({ action: NONE }), 'old'],
      [control({}), 'new'],
    ] as const) {
      const t = setup(row);
      await t.firmware.remove(id);
      expect(t.files()).not.toContain(id);
    }
    await expect(setup(null).firmware.remove('nobody')).rejects.toThrow('no such update file');
  });

  it('is deleted after the stop the refusal asks for', async () => {
    const t = setup(control({}));
    await expect(t.firmware.remove('old')).rejects.toThrow(/stop the update first/);
    await t.updates.stop();
    await t.firmware.remove('old');
    expect(t.files()).toEqual(['new', 'next']);
  });

  it('one deletion or start at a time: a file being started is not deleted under it', async () => {
    const t = setup(null);
    const started = t.updates.start(['new']);
    await expect(t.firmware.remove('new')).rejects.toThrow(/stop the update first/);
    expect((await started).step).toBe('bringing');
  });
});

describe('a network whose update lost its file gets free by itself', () => {
  it.each([BRING, INSTALL])('at the start of an update (action %i)', async (action) => {
    const t = setup(control({ ...lost, action }));
    expect((await t.updates.status()).step).toBe('none');
    expect((await t.updates.start(['new'])).step).toBe('bringing');
    expect(t.told).toEqual([
      { code: 'GW-01', processId: 8, imageId: 2, length: 100, action: BRING },
    ]);
  });

  it("at the backend's start: ended, and the gateways told none", async () => {
    const t = setup(control({ ...lost, queue: ['next'] }));
    await t.updates.onApplicationBootstrap();
    expect(t.row()).toMatchObject({ firmwareId: null, action: NONE, queue: [], processId: 7 });
    expect(t.told).toEqual([{ code: 'GW-01', processId: 7, imageId: 0, length: 0, action: NONE }]);
  });

  it('one stopped by hand before: the gateways are told, for they never were', async () => {
    const t = setup(control({ ...lost, action: NONE }));
    await t.updates.onApplicationBootstrap();
    expect(t.told).toMatchObject([{ code: 'GW-01', action: NONE }]);
  });

  it('a gateway added then is told none and gets no file', async () => {
    const t = setup(control({ ...lost, action: NONE }));
    await t.ctl.toGateway('g1');
    expect(t.told).toMatchObject([{ code: 'GW-01', action: NONE }]);
    expect(t.sent).toEqual([]);
  });

  it('an update with its file: told as it stands, for the backend may have ended before', async () => {
    for (const action of [BRING, INSTALL, NONE]) {
      const t = setup(control({ action }));
      await t.updates.onApplicationBootstrap();
      expect(t.told).toEqual([{ code: 'GW-01', processId: 7, imageId: 1, length: 100, action }]);
      expect(t.sent).toEqual([]);
      expect(t.row().action).toBe(action);
    }
  });

  it('no update yet: nothing is told', async () => {
    const t = setup(null);
    await t.updates.onApplicationBootstrap();
    expect(t.told).toEqual([]);
  });

  it('a backend that cannot read its database then still starts', async () => {
    const t = setup(control(lost));
    t.ctl.row = async () => {
      throw new Error('no database');
    };
    Object.assign(t.updates, { log: { error() {} } });
    await expect(t.updates.onApplicationBootstrap()).resolves.toBeUndefined();
  });
});

describe('the rule', () => {
  it('a row without its file offers none', () => {
    expect(offersFile(null)).toBe(false);
    expect(offersFile(control(lost))).toBe(false);
    expect(offersFile(control({ action: NONE }))).toBe(false);
    expect(offersFile(control({ action: BRING }))).toBe(true);
    expect(keptBecause(control({ ...lost, queue: ['next'] }), 'next')).toBeNull();
  });
});

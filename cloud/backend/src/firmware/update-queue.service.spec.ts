// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { UpdateControlRow } from '../db/schema/update-control.js';
import { UpdateControlService, type UpdateFileHead } from './update-control.service.js';
import type { NodeRow } from './update-nodes.js';
import { BRING, INSTALL } from './update-queue.js';
import { UpdateQueueService } from './update-queue.service.js';

// These read the environment at import; the tests need none of them.
vi.mock('../db/db.module.js', () => ({ DB: Symbol('DB') }));
vi.mock('../ingress/mqtt-publisher.service.js', () => ({ MqttPublisherService: class {} }));
vi.mock('../realtime/realtime.gateway.js', () => ({ RealtimeGateway: class {} }));

const thingy: UpdateFileHead = { id: 't', hwModel: 64, version: '0.1.22+0', imageId: 1, size: 100 };
const dk: UpdateFileHead = { id: 'd', hwModel: 65, version: '0.1.22+0', imageId: 2, size: 100 };
const files = [thingy, dk];

const node = (hwModel: number, firmware: string, u: Partial<NodeRow['u']> | null = null) =>
  ({ d: { hwModel, firmware }, u }) as NodeRow;
const row = (over: Partial<UpdateControlRow>): UpdateControlRow => ({
  id: 1,
  firmwareId: 't',
  processId: 3,
  action: INSTALL,
  queue: ['d'],
  autoInstall: true,
  updatedAt: new Date(0),
  ...over,
});

/* The control row in memory; `exclusive` is the real one. */
function setup(start: UpdateControlRow, nodes: NodeRow[]) {
  const real = new UpdateControlService(null as never, null as never, null as never);
  const state = { row: start, brought: [] as string[], installs: 0 };
  const control = {
    exclusive: <T>(fn: () => Promise<T>) => real.exclusive(fn),
    row: async () => state.row,
    head: async (id: string) => files.find((f) => f.id === id) as UpdateFileHead,
    heads: async (ids: string[]) => files.filter((f) => ids.includes(f.id)),
    bring: async (f: UpdateFileHead, prev: UpdateControlRow, queue: string[], auto: boolean) => {
      state.brought.push(f.id);
      state.row = row({
        firmwareId: f.id,
        processId: prev.processId + 1,
        action: BRING,
        queue,
        autoInstall: auto,
      });
    },
    takeIntoUse: async (prev: UpdateControlRow) => {
      state.installs += 1;
      state.row = { ...prev, action: INSTALL, autoInstall: true };
    },
    write: async (v: UpdateControlRow) => {
      state.row = v;
    },
  };
  const db = { select: () => ({ from: () => ({ leftJoin: async () => nodes }) }) };
  const svc = new UpdateQueueService(
    db as unknown as Db,
    control as unknown as UpdateControlService,
  );
  return { svc, state };
}

describe('the update goes on by itself', () => {
  it('starts the next file once, also when two reports arrive together', async () => {
    const { svc, state } = setup(row({}), [node(64, '0.1.22+0'), node(65, '0.1.21+0')]);
    await Promise.all([svc.check(), svc.check()]);
    expect(state.brought).toEqual(['d']);
    expect(state.row).toMatchObject({ firmwareId: 'd', processId: 4, action: BRING, queue: [] });
    expect(state.row.autoInstall).toBe(true);
  });

  it('goes on past a node switched off once the first file is installed', async () => {
    const { svc, state } = setup(row({}), [
      node(64, '0.1.22+0'),
      node(64, '0.1.21+0', { processId: 2, imageId: 1, state: 'has_file', forThisNode: true }), // off since then
      node(65, '0.1.21+0'),
    ]);
    await svc.check();
    expect(state.brought).toEqual(['d']);
  });

  it('installs a later file when its last node has it', async () => {
    const has = { processId: 4, imageId: 2, state: 'has_file', forThisNode: true };
    const { svc, state } = setup(row({ firmwareId: 'd', processId: 4, action: BRING, queue: [] }), [
      node(64, '0.1.22+0'),
      node(65, '0.1.21+0', has),
    ]);
    await svc.check();
    expect(state.installs).toBe(1);
    expect(state.row.action).toBe(INSTALL);
  });

  it('does not count a report on an earlier file', async () => {
    const old = { processId: 3, imageId: 1, state: 'has_file', forThisNode: true };
    const { svc, state } = setup(row({ firmwareId: 'd', processId: 4, action: BRING, queue: [] }), [
      node(65, '0.1.21+0', old),
    ]);
    await svc.check();
    expect(state.installs).toBe(0);
  });

  it('leaves the first file to the operator', async () => {
    const has = { processId: 3, imageId: 1, state: 'has_file', forThisNode: true };
    const { svc, state } = setup(row({ action: BRING, autoInstall: false }), [
      node(64, '0.1.21+0', has),
      node(65, '0.1.21+0'),
    ]);
    await svc.check();
    expect(state.installs).toBe(0);
    expect(state.brought).toEqual([]);
  });
});

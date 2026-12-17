// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateNode } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import type { NodeUpdateRow } from '../db/schema/node-updates.js';
import { allDone, type NodeRow, notItsFile, queueNodes, updateNodes } from './update-nodes.js';

const node = (over: Partial<UpdateNode>): UpdateNode => ({
  deviceId: '00000000-0000-4000-8000-000000000001',
  name: 'A',
  hwModel: 65,
  firmware: '0.1.24+0',
  state: 'has_file',
  percent: 100,
  passesOn: false,
  notItsFile: false,
  reason: null,
  at: null,
  seenAt: null,
  ...over,
});

describe('an update that is done stays in effect', () => {
  it('is done when every node of the model runs the version', () => {
    expect(allDone([node({}), node({ name: 'B' })], '0.1.24+0')).toBe(true);
  });

  it('counts a node that failed as done: it does not try the same file again', () => {
    const failed = node({ firmware: '0.1.23+0', state: 'failed', reason: 'not_started' });
    expect(allDone([node({}), failed], '0.1.24+0')).toBe(true);
  });

  it('is not done while a node of the model still has to install it', () => {
    expect(allDone([node({}), node({ firmware: '0.1.23+0', state: null })], '0.1.24+0')).toBe(
      false,
    );
  });

  it('does not wait for a node of another model that passes the file on', () => {
    const router = node({ hwModel: 64, firmware: '0.1.23+0', passesOn: true });
    expect(allDone([node({}), router], '0.1.24+0')).toBe(true);
  });

  it("does not wait for a node of the model whose file is another product's", () => {
    const other = node({ firmware: '0.1.3+0', notItsFile: true });
    expect(allDone([node({}), other], '0.1.24+0')).toBe(true);
  });
});

const report = (over: Partial<NodeUpdateRow>): NodeUpdateRow => ({
  deviceId: 'd',
  processId: 7,
  imageId: 2,
  state: 'receiving',
  percent: 40,
  forThisNode: false,
  headerRead: false,
  reason: null,
  at: new Date(0),
  ...over,
});

describe("a node's report on whose the file is", () => {
  it('says not its own once the header is read and the file is not its own', () => {
    expect(notItsFile(report({ headerRead: true }))).toBe(true);
    expect(notItsFile(report({ headerRead: true, forThisNode: true }))).toBe(false);
  });

  it('does not know yet before the header: the node is counted', () => {
    expect(notItsFile(report({}))).toBe(false);
    expect(notItsFile(report({ state: 'waiting', percent: 0 }))).toBe(false);
  });

  it("reads an older node's report: not in it, or holds the file as another's", () => {
    expect(notItsFile(report({ state: 'not_in', percent: 0 }))).toBe(true);
    expect(notItsFile(report({ state: 'has_file', percent: 100 }))).toBe(true);
    expect(notItsFile(report({ state: 'has_file', forThisNode: true }))).toBe(false);
    expect(notItsFile(report({ state: 'failed', reason: 'no_room' }))).toBe(false);
  });
});

describe('the nodes of the current file', () => {
  const current = { processId: 7, imageId: 2, hwModel: 65 };
  const row = (name: string, u: Partial<NodeUpdateRow> | null, firmware = '0.1.23+0') =>
    ({
      d: { id: name, name, code: name, hwModel: 65, firmware, lastSeenAt: null },
      u: u ? report(u) : null,
    }) as NodeRow;

  it("leaves another product's router out of the queue's count and lists it as such", () => {
    const rows = [
      row('A', { state: 'has_file', forThisNode: true, headerRead: true }),
      row('P', { state: 'receiving', headerRead: true }),
      row('Q', { state: 'has_file', forThisNode: true }, '0.1.23+0'),
    ];
    expect(queueNodes(rows, current).map((n) => [n.hasFile, n.notItsFile])).toEqual([
      [true, false],
      [false, true],
      [true, false],
    ]);
    const listed = updateNodes(rows, current);
    expect(listed.map((n) => n.name)).toEqual(['A', 'Q', 'P']);
    expect(listed.find((n) => n.name === 'P')?.notItsFile).toBe(true);
  });

  it('reads a report on an earlier file as none', () => {
    const rows = [row('P', { processId: 6, state: 'not_in' })];
    expect(queueNodes(rows, current)[0]).toMatchObject({ hasFile: false, notItsFile: false });
    expect(updateNodes(rows, current)[0]).toMatchObject({ state: null, notItsFile: false });
  });
});

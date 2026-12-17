// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateNode } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { ANSWER_S, GIVE_UP_S, nodeText } from './update-text.js';

const T0 = new Date('2026-12-09T14:00:00Z');
const node = (over: Partial<UpdateNode> = {}): UpdateNode => ({
  deviceId: '00000000-0000-4000-8000-000000000001',
  name: 'Node 1',
  hwModel: 64,
  firmware: '0.1.4+0',
  state: null,
  percent: 0,
  passesOn: false,
  notItsFile: false,
  reason: null,
  at: null,
  seenAt: new Date(T0.getTime() + 5_000),
  ...over,
});
const at = (s: number) => ({ step: 'bringing', since: T0, now: T0.getTime() + s * 1000 });

describe('a node in an update', () => {
  it('is told, and says so while it may still answer', () => {
    expect(nodeText(node(), '0.1.5+0', at(20))).toEqual({
      text: 'notified, download not started yet',
      tone: 'live',
    });
  });

  it('is told again while it has not answered, then does not answer', () => {
    expect(nodeText(node(), '0.1.5+0', at(ANSWER_S + 30))).toEqual({
      text: 'download not started yet, notified again',
      tone: 'live',
    });
    const heard = node({ seenAt: new Date(T0.getTime() + (GIVE_UP_S - 5) * 1000) });
    expect(nodeText(heard, '0.1.5+0', at(GIVE_UP_S + 10))).toEqual({
      text: 'download not started',
      tone: 'warn',
    });
  });

  it('is not reachable when not heard for minutes', () => {
    expect(nodeText(node({ seenAt: T0 }), '0.1.5+0', at(200))).toEqual({
      text: 'not reachable',
      tone: 'warn',
    });
  });

  it('moves while it waits, receives and installs', () => {
    expect(nodeText(node({ state: 'waiting' }), '0.1.5+0', at(10)).tone).toBe('live');
    expect(nodeText(node({ state: 'receiving', percent: 40 }), '0.1.5+0', at(10))).toEqual({
      text: 'downloading, 40 %',
      tone: 'live',
    });
    expect(nodeText(node({ state: 'installing' }), '0.1.5+0', at(10)).tone).toBe('live');
  });

  it('says downloaded while it checks the file, not 100 %', () => {
    expect(nodeText(node({ state: 'receiving', percent: 100 }), '0.1.5+0', at(10))).toEqual({
      text: 'downloaded, checking it',
      tone: 'live',
    });
  });

  it('is updated once it runs the version, whatever it said before', () => {
    expect(nodeText(node({ firmware: '0.1.5+0', state: 'receiving' }), '0.1.5+0', at(10))).toEqual({
      text: 'updated',
      tone: 'ok',
    });
  });

  it('reads the dates as the API sends them: text', () => {
    const since = T0.toISOString() as unknown as Date;
    expect(
      nodeText(node(), '0.1.5+0', { step: 'bringing', since, now: T0.getTime() + 400_000 }).tone,
    ).toBe('warn');
  });

  it('says the install was sent to a node that has the file, then that it has not installed', () => {
    const inst = (s: number) => ({ step: 'installing', since: T0, now: T0.getTime() + s * 1000 });
    const has = node({ state: 'has_file', seenAt: new Date(T0.getTime() + 395_000) });
    expect(nodeText(has, '0.1.5+0', inst(20))).toEqual({
      text: 'install sent, not started yet',
      tone: 'live',
    });
    expect(nodeText(has, '0.1.5+0', inst(400))).toEqual({
      text: 'has not installed',
      tone: 'warn',
    });
    expect(nodeText(has, '0.1.5+0', at(20)).text).toBe('downloaded');
  });

  it("says another product's file is not waited for, not that it waits", () => {
    const inst = { step: 'installing', since: T0, now: T0.getTime() + 400_000 };
    expect(nodeText(node({ state: 'has_file', notItsFile: true }), '0.1.5+0', inst)).toEqual({
      text: "another product's file: passes it on",
      tone: 'off',
    });
    expect(nodeText(node({ state: 'not_in', notItsFile: true }), '0.1.5+0', at(20))).toEqual({
      text: 'not its file',
      tone: 'off',
    });
  });

  it('says nothing live once the update is stopped', () => {
    expect(
      nodeText(node(), '0.1.5+0', { step: 'stopped', since: T0, now: T0.getTime() }).tone,
    ).toBe('off');
  });
});

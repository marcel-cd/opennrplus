// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import {
  BRING,
  INSTALL,
  NONE,
  nodesToUpdate,
  type QueueFile,
  type QueueNode,
  type QueueState,
  queueStep,
  queueWaits,
} from './update-queue.js';

const thingy: QueueFile = { id: 'file-thingy', hwModel: 64, version: '0.1.22+0' };
const dk: QueueFile = { id: 'file-dk', hwModel: 65, version: '0.1.22+0' };
const other: QueueFile = { id: 'file-other', hwModel: 66, version: '0.1.22+0' };

const node = (
  hwModel: number,
  firmware: string,
  hasFile = false,
  over: Partial<QueueNode> = {},
): QueueNode => ({ hwModel, firmware, hasFile, installs: false, notItsFile: false, ...over });
const state = (over: Partial<QueueState>): QueueState => ({
  action: BRING,
  autoInstall: false,
  file: thingy,
  queue: [dk],
  nodes: [],
  ...over,
});

describe('the nodes a file is for', () => {
  it('are those of its model that do not run its version', () => {
    const nodes = [node(64, '0.1.21+0'), node(64, '0.1.22+0'), node(65, '0.1.21+0')];
    expect(nodesToUpdate(thingy, nodes)).toEqual([nodes[0]]);
  });
});

describe('an update for several hardware models', () => {
  it('waits for the operator to install the first file', () => {
    const nodes = [node(64, '0.1.21+0', true), node(65, '0.1.21+0')];
    expect(queueStep(state({ nodes }))).toEqual({ kind: 'nothing' });
  });

  it('does nothing while the nodes install the current file', () => {
    const nodes = [node(64, '0.1.22+0'), node(64, '0.1.21+0', true), node(65, '0.1.21+0')];
    expect(queueStep(state({ action: INSTALL, autoInstall: true, nodes }))).toEqual({
      kind: 'nothing',
    });
  });

  it('starts the next file once every node of the model runs the version', () => {
    const nodes = [node(64, '0.1.22+0'), node(64, '0.1.22+0'), node(65, '0.1.21+0')];
    expect(queueStep(state({ action: INSTALL, autoInstall: true, nodes }))).toEqual({
      kind: 'next',
      firmwareId: 'file-dk',
      queue: [],
    });
  });

  it('keeps the files after the next one in the queue', () => {
    const nodes = [node(64, '0.1.22+0'), node(65, '0.1.21+0'), node(66, '0.1.21+0')];
    const s = state({ action: INSTALL, autoInstall: true, queue: [dk, other], nodes });
    expect(queueStep(s)).toEqual({ kind: 'next', firmwareId: 'file-dk', queue: ['file-other'] });
  });

  it('passes over a queued file whose nodes run its version already', () => {
    const nodes = [node(64, '0.1.22+0'), node(65, '0.1.22+0'), node(66, '0.1.21+0')];
    const s = state({ action: INSTALL, autoInstall: true, queue: [dk, other], nodes });
    expect(queueStep(s)).toEqual({ kind: 'next', firmwareId: 'file-other', queue: [] });
  });

  it('empties a queue in which no file has a node to update', () => {
    const nodes = [node(64, '0.1.22+0'), node(65, '0.1.22+0')];
    expect(queueStep(state({ action: INSTALL, autoInstall: true, nodes }))).toEqual({
      kind: 'drop',
    });
  });

  it('stays as it is when the last file is installed', () => {
    const nodes = [node(64, '0.1.22+0'), node(65, '0.1.22+0')];
    const s = state({ action: INSTALL, autoInstall: true, file: dk, queue: [], nodes });
    expect(queueStep(s)).toEqual({ kind: 'nothing' });
  });

  it('installs a later file by itself once every node it is for has it', () => {
    const nodes = [node(64, '0.1.22+0'), node(65, '0.1.21+0', true), node(65, '0.1.22+0')];
    const s = state({ autoInstall: true, file: dk, queue: [], nodes });
    expect(queueStep(s)).toEqual({ kind: 'install' });
  });

  it('does not install a later file while one of its nodes lacks it', () => {
    const nodes = [node(65, '0.1.21+0', true), node(65, '0.1.21+0')];
    const s = state({ autoInstall: true, file: dk, queue: [], nodes });
    expect(queueStep(s)).toEqual({ kind: 'nothing' });
  });

  it('does not count a router of another model that holds the file', () => {
    const nodes = [node(64, '0.1.22+0', true), node(65, '0.1.21+0')];
    const s = state({ autoInstall: true, file: dk, queue: [], nodes });
    expect(queueStep(s)).toEqual({ kind: 'nothing' });
  });

  it('goes on to the next file when nobody is left to install a later one', () => {
    const nodes = [node(65, '0.1.22+0'), node(66, '0.1.21+0')];
    const s = state({ autoInstall: true, file: dk, queue: [other], nodes });
    expect(queueStep(s)).toEqual({ kind: 'next', firmwareId: 'file-other', queue: [] });
  });

  it('goes on before the first install when the nodes were updated another way', () => {
    const nodes = [node(64, '0.1.22+0'), node(65, '0.1.21+0')];
    expect(queueStep(state({ nodes }))).toEqual({ kind: 'next', firmwareId: 'file-dk', queue: [] });
  });

  it('goes on once installed when a node left out never got the file', () => {
    // Installed "even if missing": one node was switched off, one failed.
    const off = node(64, '0.1.21+0');
    const failed = node(64, '0.1.21+0');
    const nodes = [node(64, '0.1.22+0'), off, failed, node(65, '0.1.21+0')];
    expect(queueStep(state({ action: INSTALL, autoInstall: true, nodes }))).toEqual({
      kind: 'next',
      firmwareId: 'file-dk',
      queue: [],
    });
  });

  it('waits for a node left out only while one that holds the file installs', () => {
    const nodes = [
      node(64, '0.1.21+0', false, { installs: true }),
      node(64, '0.1.21+0'),
      node(65, '0.1.21+0'),
    ];
    expect(queueStep(state({ action: INSTALL, autoInstall: true, nodes }))).toEqual({
      kind: 'nothing',
    });
  });

  it('stays with the last file when a node was left out', () => {
    const nodes = [node(65, '0.1.22+0'), node(65, '0.1.21+0')];
    const s = state({ action: INSTALL, autoInstall: true, file: dk, queue: [], nodes });
    expect(queueStep(s)).toEqual({ kind: 'nothing' });
  });

  it("does not wait for a node of the model whose file is another product's", () => {
    const other = node(65, '0.1.21+0', false, { notItsFile: true });
    const later = state({ autoInstall: true, file: dk, queue: [], nodes: [] });
    // A later file installs once every node it is for has it.
    expect(queueStep({ ...later, nodes: [node(65, '0.1.21+0', true), other] })).toEqual({
      kind: 'install',
    });
    // Every other node of the model runs the version: the next file starts.
    const nodes = [node(64, '0.1.22+0'), { ...other, hwModel: 64 }, node(65, '0.1.21+0')];
    expect(queueStep(state({ nodes }))).toEqual({ kind: 'next', firmwareId: 'file-dk', queue: [] });
  });

  it('reads the nodes only while a file can follow or be installed', () => {
    expect(queueWaits({ action: BRING, autoInstall: false }, 0)).toBe(false);
    expect(queueWaits({ action: BRING, autoInstall: false }, 1)).toBe(true);
    expect(queueWaits({ action: BRING, autoInstall: true }, 0)).toBe(true);
    expect(queueWaits({ action: INSTALL, autoInstall: true }, 0)).toBe(false);
    expect(queueWaits({ action: INSTALL, autoInstall: true }, 1)).toBe(true);
    expect(queueWaits({ action: NONE, autoInstall: true }, 1)).toBe(false);
  });

  it('does nothing without an update or after a stop', () => {
    const nodes = [node(64, '0.1.22+0'), node(65, '0.1.21+0')];
    expect(queueStep(state({ file: null, nodes }))).toEqual({ kind: 'nothing' });
    expect(queueStep(state({ action: NONE, autoInstall: true, nodes }))).toEqual({
      kind: 'nothing',
    });
  });
});

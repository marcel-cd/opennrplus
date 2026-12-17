// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage, UpdateNode, UpdateStatus } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { updateFlow } from './update-flow.js';

const T0 = new Date('2026-12-09T14:00:00Z');
const file = { version: '0.1.6+0', hwModel: 64, imageId: 0x760f } as FirmwareImage;
const node = (name: string, over: Partial<UpdateNode> = {}): UpdateNode => ({
  deviceId: `00000000-0000-4000-8000-00000000000${name.length}`,
  name,
  hwModel: 64,
  firmware: '0.1.5+0',
  state: null,
  percent: 0,
  passesOn: false,
  notItsFile: false,
  reason: null,
  at: null,
  seenAt: T0,
  ...over,
});
const status = (nodes: UpdateNode[], over: Partial<UpdateStatus> = {}): UpdateStatus =>
  ({
    step: 'bringing',
    firmwareId: '00000000-0000-4000-8000-0000000000aa',
    processId: 6,
    since: T0,
    nodes,
    next: [],
    autoInstall: false,
    gateways: [
      {
        gatewayId: 'g',
        code: 'GW-01',
        name: null,
        imageId: 0x760f,
        stored: true,
        reason: null,
        at: T0,
      },
    ],
    ...over,
  }) as UpdateStatus;
const at = (s: number) => T0.getTime() + s * 1000;

describe('the stages of an update on the page', () => {
  it('sends the firmware to the gateway first', () => {
    const st = status([node('A')], { gateways: [] });
    const f = updateFlow(st, file, at(2));
    expect(f.stage).toBe('sending');
    expect(f.summary.text).toBe('The firmware is on its way to the gateway');
    expect(f.action).toBeNull();
  });

  it('brings it to the nodes, with the progress of each', () => {
    const f = updateFlow(
      status([node('A', { state: 'has_file' }), node('B', { state: 'receiving', percent: 50 })]),
      file,
      at(20),
    );
    expect(f.stage).toBe('bringing');
    expect(f.step).toBe(0);
    expect(f.summary.text).toBe('1 of 2 nodes have downloaded the firmware');
    expect(f.percent).toBe(75);
    expect(f.action).toBeNull();
    expect(f.attention).toBeNull();
  });

  it('says a node that has not started is notified again, with nothing to do', () => {
    const st = status([node('A', { state: 'has_file' }), node('B')]);
    expect(updateFlow(st, file, at(30)).attention).toBeNull();
    const f = updateFlow(st, file, at(120));
    expect(f.attention).toBeNull();
    expect(f.hint).toBe(
      'B has not started the download yet. Nodes that sleep start at their next wake-up, and the gateway notifies them again within 5 minutes — nothing to do.',
    );
  });

  it('says what it means when an online node does not start, and what to do', () => {
    const st = status([node('A', { state: 'has_file' }), node('B', { seenAt: new Date(at(380)) })]);
    const f = updateFlow(st, file, at(400));
    expect(f.attention?.tone).toBe('warn');
    expect(f.attention?.title).toBe('B has not started the download');
    expect(f.attention?.text).toMatch(
      /^It is online \(last heard .* ago\), but has not started the download in 7 min, though the gateway notified it again\. Restart it \(switch it off and on\): it joins again and starts the download\.$/,
    );
    expect(f.attention?.install).toEqual({
      label: 'Install now on A',
      note: 'B stays on 0.1.5+0 — you can update it later.',
    });
  });

  it('says at once when a node is not reachable', () => {
    const st = status([
      node('A', { state: 'has_file' }),
      node('B', { seenAt: new Date(at(-200)) }),
    ]);
    const f = updateFlow(st, file, at(30));
    expect(f.attention?.title).toBe('B is not reachable');
    expect(f.attention?.text).toBe(
      'It has not been heard for 4 min — switched off, out of range, or its router restarted. It starts the download by itself once it is back.',
    );
    expect(f.attention?.install?.label).toBe('Install now on A');
  });

  it('says why a node cannot install it', () => {
    const st = status([
      node('A', { state: 'has_file' }),
      node('B', { state: 'failed', reason: 'no_key' }),
    ]);
    const f = updateFlow(st, file, at(40));
    expect(f.attention).toEqual({
      tone: 'err',
      title: 'B cannot install this update',
      text: 'It has no update key.',
      install: { label: 'Install now on A', note: 'B stays on 0.1.5+0 — you can update it later.' },
    });
  });

  it('is ready to install once every node has it', () => {
    const f = updateFlow(
      status([node('A', { state: 'has_file' }), node('B', { state: 'has_file' })]),
      file,
      at(60),
    );
    expect(f.stage).toBe('ready');
    expect(f.step).toBe(1);
    expect(f.action).toEqual({ kind: 'install', label: 'Install on 2 nodes' });
  });

  it('counts the nodes back with the new version while they install', () => {
    const st = status([node('A', { firmware: '0.1.6+0' }), node('B', { state: 'installing' })], {
      step: 'installing',
    });
    const f = updateFlow(st, file, at(90));
    expect(f.stage).toBe('installing');
    expect(f.summary.text).toBe('1 of 2 nodes run 0.1.6+0');
    expect(f.percent).toBe(50);
  });

  it('says when a node has the firmware but has not installed it, and what to do', () => {
    const late = (s: number) =>
      updateFlow(
        status(
          [
            node('A', { firmware: '0.1.6+0' }),
            node('B', { state: 'has_file', seenAt: new Date(at(s - 10)) }),
          ],
          { step: 'installing' },
        ),
        file,
        at(s),
      );
    expect(late(60).attention).toBeNull();
    const f = late(400);
    expect(f.attention?.title).toBe('B has not installed the firmware');
    expect(f.attention?.text).toContain('Restart it');
  });

  it('is done when every node runs it, and only then offers Finish', () => {
    const f = updateFlow(
      status([node('A', { firmware: '0.1.6+0' })], { step: 'installing' }),
      file,
      at(120),
    );
    expect(f.stage).toBe('done');
    expect(f.summary.text).toBe('The node runs 0.1.6+0');
    expect(f.action).toBeNull();
  });

  it('does not offer Finish while another model is still to come', () => {
    const next = [
      { firmwareId: '00000000-0000-4000-8000-0000000000bb', version: '0.1.6+0', hwModel: 65 },
    ];
    const f = updateFlow(
      status([node('A', { firmware: '0.1.6+0' })], { step: 'installing', next }),
      file,
      at(120),
    );
    expect(f.stage).toBe('done');
    expect(f.action).toBeNull();
    expect(f.hint).toBe('The update of nRF9151 DK as a node starts next.');
  });

  it('leaves out a node of another model', () => {
    const f = updateFlow(
      status([
        node('A', { state: 'has_file' }),
        node('D', { hwModel: 65, passesOn: true, state: 'receiving' }),
      ]),
      file,
      at(20),
    );
    expect(f.stage).toBe('ready');
    expect(f.todo.map((n) => n.name)).toEqual(['A']);
  });

  it("leaves out a node of the model whose file is another product's", () => {
    const f = updateFlow(
      status([
        node('A', { state: 'has_file' }),
        node('P', { state: 'has_file', notItsFile: true }),
        node('Q', { state: 'not_in', notItsFile: true }),
      ]),
      file,
      at(20),
    );
    expect(f.stage).toBe('ready');
    expect(f.todo.map((n) => n.name)).toEqual(['A']);
    expect(f.action?.label).toBe('Install on 1 node');
  });

  it('counts the other models of the update at its end', () => {
    const st = status([node('A', { firmware: '0.1.6+0' })], { step: 'installing' });
    const f = updateFlow(st, file, T0.getTime(), [{ hwModel: 65, nodes: 3 }]);
    expect(f.stage).toBe('done');
    expect(f.summary.text).toBe('All 4 nodes run 0.1.6+0');
    expect(f.hint).toMatch(/^The update is done\. .*: 1 node; .*: 3 nodes\.$/);
  });
});

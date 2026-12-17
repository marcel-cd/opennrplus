// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { modelsOnVersion, updateVersions } from './update-versions.js';

const file = (id: string, hwModel: number, version: string) =>
  ({ id, hwModel, version }) as FirmwareImage;
const node = (hwModel: number | null, firmware: string | null) => ({ hwModel, firmware });

describe('the firmware versions on the Updates page', () => {
  const network = [node(64, '0.1.21+0'), node(64, '0.1.22+0'), node(65, '0.1.21+0')];

  it('puts the files of one version together, one per hardware model', () => {
    const [v, old] = updateVersions(
      [file('t22', 64, '0.1.22+0'), file('d22', 65, '0.1.22+0'), file('t21', 64, '0.1.21+0')],
      network,
    );
    expect(v?.version).toBe('0.1.22+0');
    expect(v?.files.map((x) => [x.file.id, x.nodes, x.todo])).toEqual([
      ['t22', 2, 1],
      ['d22', 1, 1],
    ]);
    expect(v?.start.map((f) => f.id)).toEqual(['t22', 'd22']);
    expect(v?.todo).toBe(2);
    expect(v?.missing).toEqual([]);
    expect(old?.version).toBe('0.1.21+0');
  });

  it('names the models in the network that have no file of the version', () => {
    const [v] = updateVersions([file('t22', 64, '0.1.22+0')], network);
    expect(v?.missing).toEqual([{ hwModel: 65, nodes: 1 }]);
    expect(v?.start.map((f) => f.id)).toEqual(['t22']);
  });

  it('leaves out a file whose nodes all run the version, and one without a node', () => {
    const [v] = updateVersions(
      [file('t22', 64, '0.1.22+0'), file('d22', 65, '0.1.22+0'), file('x22', 66, '0.1.22+0')],
      [node(64, '0.1.22+0'), node(65, '0.1.21+0')],
    );
    expect(v?.start.map((f) => f.id)).toEqual(['d22']);
    expect(v?.todo).toBe(1);
    expect(v?.files.map((x) => x.nodes)).toEqual([1, 1, 0]);
  });

  it('uses the newer of two uploads of the same version and model', () => {
    const [v] = updateVersions([file('new', 64, '0.1.22+0'), file('old', 64, '0.1.22+0')], network);
    expect(v?.start.map((f) => f.id)).toEqual(['new']);
    expect(v?.files.map((x) => x.replaced)).toEqual([false, true]);
    expect(v?.todo).toBe(1);
  });

  it('has nothing to start when every node runs the version', () => {
    const [v] = updateVersions([file('t22', 64, '0.1.22+0')], [node(64, '0.1.22+0')]);
    expect(v?.start).toEqual([]);
    expect(v?.todo).toBe(0);
  });

  it('does not count a node whose model is not known yet', () => {
    const [v] = updateVersions([file('t22', 64, '0.1.22+0')], [node(null, null)]);
    expect(v?.missing).toEqual([]);
    expect(v?.files[0]?.nodes).toBe(0);
  });
});

describe('the other models an update brought to the version', () => {
  const files = [file('a', 64, '0.1.24+0'), file('b', 65, '0.1.24+0'), file('c', 66, '0.1.23+0')];

  it('names a model whose nodes all run the version, not the current one', () => {
    const net = [node(64, '0.1.24+0'), node(64, '0.1.24+0'), node(65, '0.1.24+0')];
    expect(modelsOnVersion(files, net, '0.1.24+0', 65)).toEqual([{ hwModel: 64, nodes: 2 }]);
  });

  it('leaves out a model with a node on another version, or without nodes', () => {
    const net = [node(64, '0.1.24+0'), node(64, '0.1.23+0'), node(65, '0.1.24+0')];
    expect(modelsOnVersion(files, net, '0.1.24+0', 65)).toEqual([]);
    expect(modelsOnVersion(files, [node(65, '0.1.24+0')], '0.1.24+0', 65)).toEqual([]);
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { updateOrder } from './update-order.js';

const file = { hwModel: 64, version: '0.1.22+0' };
const queued = (hwModel: number, version = '0.1.22+0') => ({
  firmwareId: `00000000-0000-4000-8000-0000000000${hwModel}`,
  version,
  hwModel,
});

describe('the order of the models in an update', () => {
  it('says nothing when no model follows', () => {
    expect(updateOrder(file, { next: [], autoInstall: false })).toBeNull();
  });

  it('names the model updated now and the one after it', () => {
    const o = updateOrder(file, { next: [queued(65)], autoInstall: false });
    expect(o?.now).toBe('Thingy:91 X (nRF9151)');
    expect(o?.after).toBe(
      'nRF9151 DK as a node, once every Thingy:91 X (nRF9151) node runs 0.1.22+0.',
    );
    expect(o?.note).toBe('You install once; the models that follow install by themselves.');
  });

  it('says that the models that follow install by themselves after the first install', () => {
    const o = updateOrder(file, { next: [queued(65)], autoInstall: true });
    expect(o?.note).toBe(
      'The models that follow install by themselves once their nodes have the firmware.',
    );
  });

  it('names the version of a file that follows when it is another one', () => {
    const o = updateOrder(file, { next: [queued(65, '0.2.0+1')], autoInstall: true });
    expect(o?.after).toContain('nRF9151 DK as a node (0.2.0+1), once every');
  });
});

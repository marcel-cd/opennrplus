// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device, Gateway, NodeRegistryEntry } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { type NodeView, nodesThrough, servingGateway } from './nodes.js';

const OLD = { id: 'gw-old', code: 'GW-01' } as Gateway;
const NEW = { id: 'gw-new', code: 'GW-02' } as Gateway;

function node(servedBy: string | null, admittedBy: string | null, committed = true): NodeView {
  return {
    device: { id: 'd', servedByGatewayId: servedBy } as Device,
    reg: {
      admittedBy,
      claimState: committed ? 'committed' : 'blocked',
    } as NodeRegistryEntry,
    name: 'n',
    model: '',
    eui64: null,
  };
}

describe('the gateway a node’s data comes through', () => {
  it('the one its last report came by', () => {
    expect(servingGateway(node('gw-new', 'GW-01'), [OLD, NEW])).toBe(NEW);
  });

  it('the admitting one’s record is gone (removed, added again): still the serving one', () => {
    expect(servingGateway(node('gw-new', null), [NEW])).toBe(NEW);
  });

  it('before its first report (a pushed row without it): the one that admitted it', () => {
    expect(servingGateway(node(null, 'GW-01'), [OLD, NEW])).toBe(OLD);
  });

  it('neither known: none', () => {
    expect(servingGateway(node(null, null), [OLD, NEW])).toBeUndefined();
  });

  it('counted per gateway, joined nodes only', () => {
    const counts = nodesThrough(
      [
        node('gw-new', 'GW-01'),
        node('gw-new', null),
        node(null, 'GW-01'),
        node('gw-new', null, false),
      ],
      [OLD, NEW],
    );
    expect(counts.get('gw-new')).toBe(2);
    expect(counts.get('gw-old')).toBe(1);
  });
});

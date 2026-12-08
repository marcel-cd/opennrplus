// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NodeRegistryEntry, PendingClaim } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { askingNodes, recentJoins } from './join-nodes.js';
import type { NodeView } from './nodes.js';

const ask = (eui64: string, gatewayCode: string | null, more: Partial<PendingClaim> = {}) =>
  ({
    eui64,
    gatewayCode,
    claimState: 'pending_admin',
    adminApproved: false,
    ...more,
  }) as PendingClaim;

describe('the nodes that ask', () => {
  const pending = [
    ask('0000000000000001', 'GW-01'),
    ask('0000000000000002', 'GW-02', { adminApproved: true }),
    ask('0000000000000003', null),
    ask('0000000000000004', 'GW-01', { claimState: 'blocked' }),
  ];

  it('every gateway: all that wait or join, not the blocked ones', () => {
    expect(askingNodes(pending, null).map((p) => p.eui64.at(-1))).toEqual(['1', '2', '3']);
  });

  it('one gateway: those that asked there, and those whose gateway is not known', () => {
    expect(askingNodes(pending, new Set(['GW-01'])).map((p) => p.eui64.at(-1))).toEqual(['1', '3']);
  });
});

describe('the nodes that joined lately', () => {
  const NOW = Date.parse('2026-12-08T09:00:00Z');
  const view = (id: string, minutesAgo: number, admittedBy: string, state = 'committed') =>
    ({
      device: { id },
      reg: {
        claimState: state,
        admittedBy,
        admittedAt: new Date(NOW - minutesAgo * 60_000),
      } as NodeRegistryEntry,
    }) as NodeView;
  const nodes = [
    view('a', 90, 'GW-01'),
    view('b', 5, 'GW-01'),
    view('c', 2, 'GW-02'),
    view('d', 1, 'GW-01', 'blocked'),
  ];

  it('within the time asked for, newest first', () => {
    expect(recentJoins(nodes, NOW - 3_600_000, null).map((n) => n.device.id)).toEqual(['c', 'b']);
  });

  it('at the gateways asked for', () => {
    const at01 = recentJoins(nodes, NOW - 3_600_000, new Set(['GW-01']));
    expect(at01.map((n) => n.device.id)).toEqual(['b']);
  });
});

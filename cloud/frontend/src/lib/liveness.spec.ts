// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device, NodeRegistryEntry } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { nodeLiveness } from './liveness.js';

const IV = 60;
const JOINED = Date.parse('2026-12-08T07:35:47Z');

function node(
  lastSeenAt: number | null,
  admittedAt: number | null = JOINED,
  offlineSince?: number,
) {
  return {
    device: {
      lastSeenAt: lastSeenAt == null ? null : new Date(lastSeenAt),
      offlineSince: offlineSince == null ? null : new Date(offlineSince),
      createdAt: new Date('2026-12-01T18:05:07Z'),
    } as Device,
    reg: { admittedAt: admittedAt == null ? null : new Date(admittedAt) } as NodeRegistryEntry,
  };
}

describe('a node’s liveness', () => {
  it('joined, no report yet: neutral for two of its intervals', () => {
    expect(nodeLiveness(node(null), IV, JOINED + 10_000)).toBe('waiting');
    expect(nodeLiveness(node(null), IV, JOINED + 119_000)).toBe('waiting');
  });

  it('then offline', () => {
    expect(nodeLiveness(node(null), IV, JOINED + 120_000)).toBe('offline');
  });

  it('heard since its join: online within three intervals, then offline', () => {
    const seen = JOINED + 30_000;
    expect(nodeLiveness(node(seen), IV, seen + 179_000)).toBe('online');
    expect(nodeLiveness(node(seen), IV, seen + 180_000)).toBe('offline');
  });

  it('heard only before its last join (released and joined again): waits as a new one', () => {
    const before = JOINED - 3_600_000;
    expect(nodeLiveness(node(before), IV, JOINED + 60_000)).toBe('waiting');
  });

  it('restarting for an update: offline at once, online when heard again', () => {
    const seen = JOINED + 30_000;
    expect(nodeLiveness(node(seen, JOINED, seen), IV, seen + 5_000)).toBe('offline');
    expect(nodeLiveness(node(seen + 40_000, JOINED, seen), IV, seen + 41_000)).toBe('online');
  });

  it('no join time in the registry: from when its device came', () => {
    const created = Date.parse('2026-12-01T18:05:07Z');
    expect(nodeLiveness(node(null, null), IV, created + 60_000)).toBe('waiting');
    expect(nodeLiveness(node(null, null), IV, created + 600_000)).toBe('offline');
  });

  it('its gateway offline: offline, whatever it reported last', () => {
    const seen = JOINED + 300_000;
    expect(nodeLiveness(node(seen), IV, seen + 5_000, false)).toBe('offline');
    expect(nodeLiveness(node(null), IV, JOINED + 10_000, false)).toBe('offline');
    expect(nodeLiveness(node(seen), IV, seen + 5_000, true)).toBe('online');
  });
});

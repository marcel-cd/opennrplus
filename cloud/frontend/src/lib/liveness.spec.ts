// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Device, NodeRegistryEntry } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { nodeLiveness } from './liveness.js';

const IV = 60;
const JOINED = Date.parse('2026-12-08T07:35:47Z');

function node(lastSeenAt: number | null, admittedAt: number | null = JOINED) {
  return {
    device: {
      lastSeenAt: lastSeenAt == null ? null : new Date(lastSeenAt),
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

  it('then silent', () => {
    expect(nodeLiveness(node(null), IV, JOINED + 120_000)).toBe('silent');
  });

  it('heard since its join: reporting within three intervals, then silent', () => {
    const seen = JOINED + 30_000;
    expect(nodeLiveness(node(seen), IV, seen + 179_000)).toBe('reporting');
    expect(nodeLiveness(node(seen), IV, seen + 180_000)).toBe('silent');
  });

  it('heard only before its last join (released and joined again): waits as a new one', () => {
    const before = JOINED - 3_600_000;
    expect(nodeLiveness(node(before), IV, JOINED + 60_000)).toBe('waiting');
  });

  it('no join time in the registry: from when its device came', () => {
    const created = Date.parse('2026-12-01T18:05:07Z');
    expect(nodeLiveness(node(null, null), IV, created + 60_000)).toBe('waiting');
    expect(nodeLiveness(node(null, null), IV, created + 600_000)).toBe('silent');
  });
});

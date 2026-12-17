// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { addRole, notAddedBecause } from './adding.network.js';

const OWNER = '6a480a9b-986a-4213-b63d-c95fadb0957b';

describe('what a gateway becomes when it is added (J3)', () => {
  it('no gateway runs the network yet: it does, nodes and all, a new board too', () => {
    expect(addRole(null, null, 0)).toBe('owner');
    expect(addRole(null, null, 12)).toBe('owner');
    expect(addRole(null, 'a-follower-gone', 3)).toBe('owner');
  });

  it('one does: a gateway without nodes follows it', () => {
    expect(addRole(OWNER, null, 0)).toBe('follower');
    expect(addRole(OWNER, 'a-follower', 0)).toBe('follower');
  });

  it('a new board of the one that runs it takes the network over', () => {
    expect(addRole(OWNER, OWNER, 0)).toBe('restore');
  });

  it('a gateway with nodes of its own is not added, and the operator is told why', () => {
    expect(addRole(OWNER, null, 1)).toBeNull();
    expect(addRole(OWNER, OWNER, 4)).toBeNull();
    expect(notAddedBecause(1)).toMatch(/its own network with 1 node,/);
    expect(notAddedBecause(4)).toMatch(/4 nodes/);
  });
});

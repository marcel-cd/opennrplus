// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { ACCEPT_CARE, acceptReason, acceptSteps, waitsToBeAccepted } from './gateway-accept.js';
import { setupPageUrl } from './gateway-adding.js';

describe('a gateway with nodes that waits to be accepted', () => {
  it('only one added with nodes that has not connected since', () => {
    expect(waitsToBeAccepted({ waitsWithNodes: 5 })).toBe(true);
    expect(waitsToBeAccepted({ waitsWithNodes: 0 })).toBe(false);
    expect(waitsToBeAccepted({ waitsWithNodes: null })).toBe(false);
  });

  it('says how many nodes it has', () => {
    expect(acceptReason(1)).toContain('with 1 node,');
    expect(acceptReason(5)).toContain('with 5 nodes,');
  });

  // The link next to it may lead to a stranger's page (a hello played again).
  it("names this cloud's address to compare, and asks for no code", () => {
    expect(acceptSteps({ cloudAddress: '192.168.1.10:3000' })[1]).toContain(
      "only if the page shows this cloud's address, http://192.168.1.10:3000.",
    );
    expect(acceptSteps({ cloudAddress: null })[1]).toContain('only if');
    expect(acceptSteps({ cloudAddress: null }).join(' ')).not.toMatch(/code/i);
    expect(ACCEPT_CARE).toContain('no pairing code');
  });
});

describe("the link to a gateway's setup page", () => {
  it.each([
    ['192.168.1.50', 'http://192.168.1.50/'],
    ['::ffff:192.168.1.50', 'http://192.168.1.50/'],
    ['fd00::1:2', 'http://[fd00::1:2]/'],
  ])('%s: %s', (ip, url) => {
    expect(setupPageUrl(ip)).toBe(url);
    expect(new URL(url).href).toBe(url);
  });

  it.each([
    null,
    '',
    'other.test',
    '192.168.1.50@other.test',
    '192.168.1.50/../x',
    'javascript:alert(1)',
    'fe80::1%eth0', // no browser takes a zone
    'dead:beef@other.test',
  ])('no address, no link: %s', (ip) => {
    expect(setupPageUrl(ip)).toBeNull();
  });
});

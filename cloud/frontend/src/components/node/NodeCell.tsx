// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { macState, num, sec } from '../../lib/diag.js';
import { Card, Fact, Facts, Hint } from '../ui/Page.js';
import type { NodeLiveProps } from './types.js';

/**
 * A router's own cell (plan 4.5g, live `cell`): it is the FT of a cell on a
 * channel of its own, and the nodes that report it as their parent hang
 * there. Its link to its own parent is the Radio link card.
 */
export function NodeCell({ live, kids }: NodeLiveProps) {
  const cell = sec(live, 'cell');
  const n = num(cell, 'children');
  const unknown = n == null ? 0 : n - kids.length;
  return (
    <Card
      title="Its cell"
      hint="It routes: it sends beacons on a channel of its own, nodes choose it as their parent, and their messages go on through it."
    >
      <Facts>
        <Fact k="State">{macState(num(cell, 'state'))}</Fact>
        <Fact k="Channel">
          {num(cell, 'carrier') ?? '—'} <Hint>· band 1, 1880–1900 MHz</Hint>
        </Fact>
        <Fact k="Nodes in it">{`${n ?? '—'} of ${num(cell, 'childrenMax') ?? '—'}`}</Fact>
        <Fact k="Its nodes">
          {kids.length === 0
            ? 'none reported yet'
            : kids.map((k, i) => (
                <span key={k.id}>
                  {i > 0 && ', '}
                  <Link to="/nodes/$nodeId" params={{ nodeId: k.id }}>
                    {k.name}
                  </Link>
                </span>
              ))}
          {kids.length > 0 && unknown > 0 && <Hint> · {unknown} more, not reported yet</Hint>}
        </Fact>
      </Facts>
      <span className="ref">
        TS 103 636-4 5.1.4 (a node chooses its FT), 6.4.3.2 (Route Info IE in its beacons)
      </span>
    </Card>
  );
}

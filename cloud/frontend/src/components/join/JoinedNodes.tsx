// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { ago } from '../../lib/format.js';
import { JOIN_HOW, type NodeView } from '../../lib/nodes.js';
import { Hint, Status } from '../ui/Page.js';

/** The nodes that joined lately, each with a link to its page. */
export function JoinedNodes({ joined, gateways }: { joined: NodeView[]; gateways: Gateway[] }) {
  if (joined.length === 0) return null;
  return (
    <ul className="join-lines">
      {joined.map((n) => {
        const gw = gateways.find((g) => g.code === n.reg?.admittedBy);
        const how = n.reg?.admittedHow ? JOIN_HOW[n.reg.admittedHow] : null;
        return (
          <li key={n.device.id}>
            <Status tone="ok">
              <span>
                Joined as{' '}
                <Link to="/nodes/$nodeId" params={{ nodeId: n.device.id }}>
                  {n.name}
                </Link>
              </span>
            </Status>{' '}
            <Hint>
              {how ? `${how} · ` : ''}
              {gw ? `${gw.name ?? gw.code} · ` : ''}
              {ago(n.reg?.admittedAt)}
            </Hint>
          </li>
        );
      })}
    </ul>
  );
}

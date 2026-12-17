// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { ago } from '../../lib/format.js';
import type { Rejoin } from '../../lib/join-nodes.js';
import { JOIN_HOW, type NodeView } from '../../lib/nodes.js';
import { Hint, Status } from '../ui/Page.js';

/** The nodes that joined lately, new ones and known ones that came back, each with a link. */
export function JoinedNodes({
  joined,
  rejoined,
  gateways,
}: {
  joined: NodeView[];
  rejoined: Rejoin[];
  gateways: Gateway[];
}) {
  if (joined.length === 0 && rejoined.length === 0) return null;
  return (
    <ul className="join-lines">
      {rejoined.map((r) => {
        const gw = gateways.find((g) => g.code === r.gatewayCode);
        return (
          <li key={`again-${r.node.device.id}`}>
            <Status tone="ok">
              <span>
                <Link to="/nodes/$nodeId" params={{ nodeId: r.node.device.id }}>
                  {r.node.name}
                </Link>{' '}
                joined again
              </span>
            </Status>{' '}
            <Hint>
              known here, no approval needed · {gw ? `${gw.name ?? gw.code} · ` : ''}
              {ago(new Date(r.at))}
            </Hint>
          </li>
        );
      })}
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

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import type { Uplink } from '../../lib/uplink.js';

/**
 * A node's parent as a link (lib/uplink.ts): its router's page, else its
 * gateway's. `onTo`: after a router, the gateway its data goes on to.
 */
export function ParentLink({ up, onTo }: { up: Uplink; onTo?: boolean }) {
  const g = up.gateway;
  const gw = g ? (
    <Link to="/gateways/$gatewayId" params={{ gatewayId: g.id }}>
      {g.name ?? g.code}
    </Link>
  ) : null;
  if (!up.router) return gw ?? <>—</>;
  return (
    <>
      <Link to="/nodes/$nodeId" params={{ nodeId: up.router.id }}>
        {up.router.name}
      </Link>
      {onTo && gw ? <> (router), then {gw}</> : null}
    </>
  );
}

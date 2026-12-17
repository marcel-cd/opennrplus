// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { GATEWAY_ONLINE_THRESHOLD_MS } from '@opennrplus/shared';
import { and, eq, isNull, ne } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { gateways } from '../db/schema/gateways.js';
import { network } from '../db/schema/network.js';

/** The gateways that run the owner's network as followers (J3). */
export interface Followers {
  count: number;
  /** Of them, the ones the cloud does not reach now: no key change starts then (K2). */
  away: number;
}

/** The followers of a gateway: none unless it is the owner. */
export async function followersOf(db: Db, gatewayId: string, now = new Date()): Promise<Followers> {
  const [row] = await db
    .select({ owner: network.ownerGatewayId })
    .from(network)
    .where(eq(network.singleton, 1))
    .limit(1);
  if (!row || row.owner !== gatewayId) return { count: 0, away: 0 };
  const rows = await db
    .select({ lastSeenAt: gateways.lastSeenAt })
    .from(gateways)
    .where(and(isNull(gateways.revokedAt), ne(gateways.id, gatewayId)));
  const cutoff = now.getTime() - GATEWAY_ONLINE_THRESHOLD_MS;
  const away = rows.filter((r) => !r.lastSeenAt || r.lastSeenAt.getTime() < cutoff).length;
  return { count: rows.length, away };
}

/** The owner's id, null without one. */
export async function ownerId(db: Db): Promise<string | null> {
  const [row] = await db
    .select({ owner: network.ownerGatewayId })
    .from(network)
    .where(eq(network.singleton, 1))
    .limit(1);
  return row?.owner ?? null;
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { and, eq, isNull, type SQL, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { registryDeviceCode } from './registry-code.js';

/**
 * The gateway that serves a node, in SQL over `devices` and
 * `node_registry`: the one its last message came through; before its
 * first, the one that admitted it. A message to the node goes there.
 */
export const servingGatewayId = sql<string>`coalesce(${devices.servedByGatewayId}, ${nodeRegistry.admittedByGatewayId})`;

/** A gateway as a message to one of its nodes needs it. */
export interface ServingGateway {
  id: string;
  code: string;
  /** When it was last heard (presence); null: never. */
  lastSeenAt: Date | null;
}

/**
 * The gateway that serves the joined node `where` names (a condition on
 * `node_registry`, e.g. its EUI-64 or its Long RD ID); null when there is
 * no such node, it was released, or it has no gateway.
 */
export async function servingGateway(db: Db, where: SQL): Promise<ServingGateway | null> {
  const [row] = await db
    .select({ id: gateways.id, code: gateways.code, lastSeenAt: gateways.lastSeenAt })
    .from(nodeRegistry)
    .innerJoin(devices, and(eq(devices.code, registryDeviceCode), isNull(devices.releasedAt)))
    .innerJoin(gateways, eq(gateways.id, servingGatewayId))
    .where(where)
    .limit(1);
  return row ?? null;
}

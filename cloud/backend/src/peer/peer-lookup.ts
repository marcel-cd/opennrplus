// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { eq, inArray } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { FIRST_LONG_RD_ID, LAST_LONG_RD_ID } from '../gateways/long-rd-id.js';
import { type ServingGateway, servingGateway } from '../nodes/serving-gateway.js';

/**
 * The gateway that serves the node with this Long RD ID, as every message
 * to a node finds it (serving-gateway.ts); null when no joined node has it.
 */
export function servingByLongRdId(db: Db, longRdId: number): Promise<ServingGateway | null> {
  // Outside a node's range there is no node, and no query with a number
  // the column cannot hold.
  if (!Number.isInteger(longRdId) || longRdId < FIRST_LONG_RD_ID || longRdId > LAST_LONG_RD_ID) {
    return Promise.resolve(null);
  }
  return servingGateway(db, eq(nodeRegistry.longRdId, longRdId));
}

/** These gateways as they are now; one that was removed is missing. */
export async function gatewaysByIds(db: Db, ids: string[]): Promise<ServingGateway[]> {
  if (ids.length === 0) return [];
  return db
    .select({ id: gateways.id, code: gateways.code, lastSeenAt: gateways.lastSeenAt })
    .from(gateways)
    .where(inArray(gateways.id, ids));
}

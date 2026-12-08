// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { nodeRegistry } from '../db/schema/node-registry.js';

/**
 * A gateway is gone — released, or its board replaced (plan 2.9): the join
 * records it held stay in the cloud, without a holder. Whichever gateway
 * serves those nodes next — another one, the same one added again, the new
 * board under the old code — has no record and asks for it; it is not
 * taken for the holder just because it has the code.
 */
export async function clearRecordHolder(db: Db, gatewayCode: string): Promise<void> {
  await db
    .update(nodeRegistry)
    .set({ joinRecordGateway: null })
    .where(eq(nodeRegistry.joinRecordGateway, gatewayCode));
}

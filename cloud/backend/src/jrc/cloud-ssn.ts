// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { nodeRegistry } from '../db/schema/node-registry.js';

/**
 * Reserve the next cloud OSCORE Sender Sequence Number (= Partial IV) for
 * a node in one atomic UPDATE. Join_Responses and management requests
 * share the counter, and a PIV used twice reuses an AES-CCM nonce.
 */
export async function reserveCloudSsn(db: Db, serial: string): Promise<number> {
  const [row] = await db
    .update(nodeRegistry)
    .set({ cloudOscoreSsn: sql`${nodeRegistry.cloudOscoreSsn} + 1` })
    .where(eq(nodeRegistry.serial, serial))
    .returning({ next: nodeRegistry.cloudOscoreSsn });
  if (!row) throw new Error(`node ${serial} not in registry`);
  return row.next - 1;
}

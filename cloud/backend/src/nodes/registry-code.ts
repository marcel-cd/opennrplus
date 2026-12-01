// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { sql } from 'drizzle-orm';
import { nodeRegistry } from '../db/schema/node-registry.js';

/**
 * A node's `devices.code`: its serial, or its EUI-64 in hex when it has
 * none (a node joined Local, without a lab registration).
 */
export function deviceCodeOf(row: { serial: string | null; eui64: Uint8Array | Buffer }): string {
  return row.serial ?? Buffer.from(row.eui64).toString('hex');
}

/** The same in SQL, to join `node_registry` to `devices`. */
export const registryDeviceCode = sql<string>`coalesce(${nodeRegistry.serial}, encode(${nodeRegistry.eui64}, 'hex'))`;

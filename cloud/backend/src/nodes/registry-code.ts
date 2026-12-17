// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createHash } from 'node:crypto';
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

/** The key fingerprint node, join server and UI show: SHA-256(x || y), 16 octets, hex. */
export function keyFingerprint(publicKey: Uint8Array): string {
  return createHash('sha256').update(publicKey).digest('hex').slice(0, 32);
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rows written before the secrets were encrypted at rest
 * (`secrets_version` 0): encrypted once, at the backend's start. Each
 * table in a transaction that locks the plain rows, so a writer at the
 * same time (a NetworkState, a join report) waits and its values win.
 */

import { and, eq, isNotNull, ne } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { network } from '../db/schema/network.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { openRecord, sealRecord } from './join-record-secret.js';
import { NETWORK_SECRETS, sealNetwork, unopenedNetwork } from './network-secrets.js';
import { SECRETS_PLAIN, type SecretBox } from './secret-box.js';

/** How many rows had plain secrets, now encrypted. */
export interface Encrypted {
  network: number;
  records: number;
}

export async function encryptPlain(db: Db, box: SecretBox): Promise<Encrypted> {
  return { network: await encryptNetwork(db, box), records: await encryptRecords(db, box) };
}

async function encryptNetwork(db: Db, box: SecretBox): Promise<number> {
  return db.transaction(async (tx) => {
    const rows = await tx
      .select()
      .from(network)
      .where(eq(network.secretsVersion, SECRETS_PLAIN))
      .for('update');
    let n = 0;
    for (const row of rows) {
      const secrets = Object.fromEntries(NETWORK_SECRETS.map((f) => [f, row[f]]));
      await tx
        .update(network)
        .set(sealNetwork(box, row.id, secrets))
        .where(eq(network.id, row.id));
      if (NETWORK_SECRETS.some((f) => row[f] != null)) n++;
    }
    return n;
  });
}

async function encryptRecords(db: Db, box: SecretBox): Promise<number> {
  return db.transaction(async (tx) => {
    const rows = await tx
      .select({ eui64: nodeRegistry.eui64, joinRecord: nodeRegistry.joinRecord })
      .from(nodeRegistry)
      .where(
        and(eq(nodeRegistry.secretsVersion, SECRETS_PLAIN), isNotNull(nodeRegistry.joinRecord)),
      )
      .for('update');
    for (const row of rows) {
      if (!row.joinRecord) continue;
      await tx
        .update(nodeRegistry)
        .set(sealRecord(box, row.eui64, row.joinRecord))
        .where(eq(nodeRegistry.eui64, row.eui64));
    }
    return rows.length;
  });
}

/** How many encrypted secrets do not open with this key (written under another one). */
export async function countUnopened(db: Db, box: SecretBox): Promise<number> {
  const nets = await db.select().from(network).where(ne(network.secretsVersion, SECRETS_PLAIN));
  const records = await db
    .select({
      eui64: nodeRegistry.eui64,
      joinRecord: nodeRegistry.joinRecord,
      secretsVersion: nodeRegistry.secretsVersion,
    })
    .from(nodeRegistry)
    .where(and(ne(nodeRegistry.secretsVersion, SECRETS_PLAIN), isNotNull(nodeRegistry.joinRecord)));
  let n = 0;
  for (const row of nets) n += unopenedNetwork(box, row);
  for (const row of records) n += openRecord(box, row.eui64, row) == null ? 1 : 0;
  return n;
}

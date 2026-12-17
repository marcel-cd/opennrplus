// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network row's secrets (J3, K2): its MAC key pairs and the join
 * servers' join key, encrypted at rest (secret-box.ts). They are written
 * together — the owner's NetworkState has all of them — so the row's
 * `secrets_version` holds for all.
 */

import { getTableName } from 'drizzle-orm';
import { type NetworkRow, network } from '../db/schema/network.js';
import { SECRETS_PLAIN, SECRETS_SEALED, type SecretBox, type SecretPlace } from './secret-box.js';

export const NETWORK_SECRETS = [
  'macIntegrityKey',
  'macCipherKey',
  'otherIntegrityKey',
  'otherCipherKey',
  'joinKey',
] as const;
export type NetworkSecret = (typeof NETWORK_SECRETS)[number];
type Secrets = { [K in NetworkSecret]: Uint8Array | null };

/** Where a secret of the network row is kept: the row's UUID binds it. */
export function networkPlace(rowId: string, field: NetworkSecret): SecretPlace {
  return { table: getTableName(network), column: network[field].name, row: rowId };
}

/**
 * A change of the row with its secrets sealed for row `rowId`; it has all of
 * them (one left out would stay as it was, under another version).
 */
export function sealNetwork<P extends Partial<Secrets>>(
  box: SecretBox,
  rowId: string,
  patch: P,
): P & { secretsVersion: number } {
  const out: Record<string, unknown> = { ...patch, secretsVersion: SECRETS_SEALED };
  for (const field of NETWORK_SECRETS) {
    if (!(field in patch)) throw new Error(`a change of the network's secrets without ${field}`);
    const value = patch[field];
    out[field] = value == null ? null : box.seal(value, networkPlace(rowId, field));
  }
  return out as P & { secretsVersion: number };
}

/**
 * The row with its secrets as the owner reported them. One that does not
 * open (written under another key) reads as missing: the owner reports it
 * again at its next connection.
 */
export function openNetwork(box: SecretBox, row: NetworkRow): NetworkRow {
  if (row.secretsVersion === SECRETS_PLAIN) return row;
  const opened: Secrets = { ...row };
  for (const field of NETWORK_SECRETS) {
    const value = row[field];
    opened[field] =
      value == null || row.secretsVersion !== SECRETS_SEALED
        ? null
        : box.tryOpen(value, networkPlace(row.id, field));
  }
  return { ...row, ...opened };
}

/** How many of the row's secrets do not open with this key. */
export function unopenedNetwork(box: SecretBox, row: NetworkRow): number {
  if (row.secretsVersion === SECRETS_PLAIN) return 0;
  return NETWORK_SECRETS.filter((field) => {
    const value = row[field];
    return value != null && box.tryOpen(value, networkPlace(row.id, field)) == null;
  }).length;
}

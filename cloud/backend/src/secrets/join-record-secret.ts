// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node's join record (J3), encrypted at rest (secret-box.ts): bound to
 * the node's row by its EUI-64, so a record never opens for another node.
 */

import { getTableName } from 'drizzle-orm';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { SECRETS_PLAIN, SECRETS_SEALED, type SecretBox, type SecretPlace } from './secret-box.js';

type RecordRow = Pick<NodeRegistryRow, 'joinRecord' | 'secretsVersion'>;

/** Where a node's record is kept: its EUI-64, 16 lower-case hex digits. */
export function recordPlace(eui64: Uint8Array): SecretPlace {
  return {
    table: getTableName(nodeRegistry),
    column: nodeRegistry.joinRecord.name,
    row: Buffer.from(eui64).toString('hex'),
  };
}

/** The columns that keep a node's record. */
export function sealRecord(
  box: SecretBox,
  eui64: Uint8Array,
  record: Uint8Array,
): { joinRecord: Buffer; secretsVersion: number } {
  return { joinRecord: box.seal(record, recordPlace(eui64)), secretsVersion: SECRETS_SEALED };
}

/**
 * The node's record as its gateway reported it; null when the cloud has
 * none, or one that does not open (written under another key: the gateway
 * that holds it reports it again after its next connect).
 */
export function openRecord(box: SecretBox, eui64: Uint8Array, row: RecordRow): Buffer | null {
  if (row.joinRecord == null) return null;
  if (row.secretsVersion === SECRETS_PLAIN) return Buffer.from(row.joinRecord);
  if (row.secretsVersion !== SECRETS_SEALED) return null;
  return box.tryOpen(row.joinRecord, recordPlace(eui64));
}

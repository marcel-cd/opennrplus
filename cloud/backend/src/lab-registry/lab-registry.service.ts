// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createHash, createPublicKey } from 'node:crypto';
import { BadRequestException, ConflictException, Inject, Injectable, Logger } from '@nestjs/common';
import type { NodeRegistryEntry, RegisterNodeInput } from '@opennrplus/shared';
import { asc } from 'drizzle-orm';
import { hasPgCode } from '../common/pg-error.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.token.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';

/**
 * One `node_registry` row per lab-flashed node. Registering a known serial
 * or EUI again is a 409 by design: the node still holds its PSK, so either
 * keep the row or delete it (factory-cli) before re-flashing.
 */
@Injectable()
export class LabRegistryService {
  private readonly log = new Logger('LabRegistry');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  async register(input: RegisterNodeInput): Promise<NodeRegistryEntry> {
    const publicKey = Buffer.from(input.publicKeyHex, 'hex');
    if (!isP256Point(publicKey)) {
      throw new BadRequestException('publicKeyHex is not a point on P-256');
    }
    try {
      const [row] = await this.db
        .insert(nodeRegistry)
        .values({
          serial: input.serial,
          eui64: Buffer.from(input.eui64, 'hex'),
          publicKey,
          hwModel: input.hwModel,
        })
        .returning();
      if (!row) throw new Error('insert returned no row');
      this.log.log(`registered node serial=${input.serial} eui64=${input.eui64}`);
      this.realtime.publishCacheInvalidate(['registered-nodes']);
      return toEntry(row);
    } catch (err) {
      // Serial PK (same node) or EUI unique index (same hardware, new serial).
      if (hasPgCode(err, '23505')) {
        throw new ConflictException(`node ${input.serial} already registered`);
      }
      throw err;
    }
  }

  /** Every row, without psk_jrc. */
  async list(): Promise<NodeRegistryEntry[]> {
    const rows = await this.db.select().from(nodeRegistry).orderBy(asc(nodeRegistry.createdAt));
    return rows.map(toEntry);
  }
}

function toEntry(row: NodeRegistryRow): NodeRegistryEntry {
  return {
    serial: row.serial,
    eui64: Buffer.from(row.eui64).toString('hex'),
    publicKeyHex: row.publicKey ? Buffer.from(row.publicKey).toString('hex') : null,
    keyFingerprint: row.publicKey ? keyFingerprint(row.publicKey) : null,
    claimState: row.claimState,
    adminApproved: row.adminApproved,
    hwModel: row.hwModel,
    longRdId: row.longRdId,
    createdAt: row.createdAt,
  };
}

/** The fingerprint node, join server and UI show: SHA-256(x || y), 16 octets. */
export function keyFingerprint(publicKey: Uint8Array): string {
  return createHash('sha256').update(publicKey).digest('hex').slice(0, 32);
}

/** x || y is a point on P-256 (OpenSSL checks it on import). */
function isP256Point(xy: Buffer): boolean {
  if (xy.length !== 64) return false;
  try {
    createPublicKey({
      key: {
        kty: 'EC',
        crv: 'P-256',
        x: xy.subarray(0, 32).toString('base64url'),
        y: xy.subarray(32).toString('base64url'),
      },
      format: 'jwk',
    });
    return true;
  } catch {
    return false;
  }
}

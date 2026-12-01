// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { BadRequestException, ConflictException, Inject, Injectable, Logger } from '@nestjs/common';
import type { NodeRegistryEntry, RegisterNodeInput } from '@opennrplus/shared';
import { asc } from 'drizzle-orm';
import { hasPgCode } from '../common/pg-error.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.token.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { parsePemPublicKeyToRawXY } from './pem.js';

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
    let factoryPubkey: Uint8Array | null = null;
    if (input.factoryPubkeyPem !== undefined) {
      try {
        factoryPubkey = parsePemPublicKeyToRawXY(input.factoryPubkeyPem);
      } catch (err) {
        throw new BadRequestException((err as Error).message);
      }
    }
    try {
      const [row] = await this.db
        .insert(nodeRegistry)
        .values({
          serial: input.serial,
          eui64: Buffer.from(input.eui64, 'hex'),
          factoryPubkey,
          pskJrc: Buffer.from(input.pskJrcHex, 'hex'),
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
    factoryPubkeyHex: row.factoryPubkey ? Buffer.from(row.factoryPubkey).toString('hex') : null,
    claimState: row.claimState,
    adminApproved: row.adminApproved,
    hwModel: row.hwModel,
    longRdId: row.longRdId,
    createdAt: row.createdAt,
  };
}

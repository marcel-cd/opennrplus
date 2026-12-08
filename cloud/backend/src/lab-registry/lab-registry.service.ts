// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createPublicKey } from 'node:crypto';
import { BadRequestException, ConflictException, Inject, Injectable, Logger } from '@nestjs/common';
import type { NodeRegistryEntry, RegisterNodeInput } from '@opennrplus/shared';
import { asc, eq } from 'drizzle-orm';
import { hasPgCode } from '../common/pg-error.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.token.js';
import { gateways } from '../db/schema/gateways.js';
import {
  type NodeRegistryShown,
  nodeRegistry,
  nodeRegistryShown,
} from '../db/schema/node-registry.js';
import { keyFingerprint } from '../nodes/registry-code.js';
import { RosterService } from '../nodes/roster.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';

/**
 * The lab registers a Known node (J2): its serial, EUI-64 and public key;
 * the gateways get it with the roster and admit it whenever joining is open
 * (plan 3.4d1). Registering a known serial or EUI again is a 409 by design:
 * keep the row, or delete it (factory-cli) first. Nodes the gateways
 * admitted without a registration are rows too (plan 3.4b); the list shows
 * them all.
 */
@Injectable()
export class LabRegistryService {
  private readonly log = new Logger('LabRegistry');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(RosterService) private readonly roster: RosterService,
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
        .returning(nodeRegistryShown);
      if (!row) throw new Error('insert returned no row');
      this.log.log(`registered node serial=${input.serial} eui64=${input.eui64}`);
      this.realtime.publishCacheInvalidate(['registered-nodes']);
      await this.roster.publishNetworkRoster();
      return toEntry(row);
    } catch (err) {
      // Serial PK (same node) or EUI unique index (same hardware, new serial).
      if (hasPgCode(err, '23505')) {
        throw new ConflictException(`node ${input.serial} already registered`);
      }
      throw err;
    }
  }

  /** Every row, with the code of the gateway that admitted it; never the record of its join. */
  async list(): Promise<NodeRegistryEntry[]> {
    const rows = await this.db
      .select({ row: nodeRegistryShown, gateway: gateways.code })
      .from(nodeRegistry)
      .leftJoin(gateways, eq(gateways.id, nodeRegistry.admittedByGatewayId))
      .orderBy(asc(nodeRegistry.createdAt));
    return rows.map((r) => toEntry(r.row, r.gateway));
  }
}

function toEntry(row: NodeRegistryShown, admittedBy: string | null = null): NodeRegistryEntry {
  return {
    serial: row.serial,
    eui64: Buffer.from(row.eui64).toString('hex'),
    publicKeyHex: row.publicKey ? Buffer.from(row.publicKey).toString('hex') : null,
    keyFingerprint: row.publicKey ? keyFingerprint(row.publicKey) : null,
    claimState: row.claimState,
    adminApproved: row.adminApproved,
    hwModel: row.hwModel,
    longRdId: row.longRdId,
    admittedHow: (row.admittedHow as NodeRegistryEntry['admittedHow']) ?? null,
    admittedBy,
    admittedAt: row.admittedAt,
    createdAt: row.createdAt,
  };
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

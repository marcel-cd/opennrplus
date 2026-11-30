// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  ConflictException,
  ForbiddenException,
  Inject,
  Injectable,
  Logger,
  NotFoundException,
} from '@nestjs/common';
import type { GatewayRegistry, RegisterGatewayInput } from '@opennrplus/shared';
import { asc, desc, eq } from 'drizzle-orm';
import { hasPgCode } from '../common/pg-error.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gatewayRegistry } from '../db/schema/gateway-registry.js';
import { ClaimService } from '../gateways/claim.service.js';

/**
 * Gateway registry: the (serial, claim_token_hash) pairs gateways claim and
 * enrol with. Written by factory-cli / `POST /api/admin/registry`.
 */
@Injectable()
export class GatewayRegistryService {
  private readonly log = new Logger('GatewayRegistry');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(ClaimService) private readonly claims: ClaimService,
  ) {}

  /**
   * Add a new factory entry. The plaintext token is hashed and the
   * plaintext is dropped — only the caller (factory line) keeps it.
   */
  async register(input: RegisterGatewayInput): Promise<GatewayRegistry> {
    const hash = this.claims.hash(input.claimToken);
    try {
      const [row] = await this.db
        .insert(gatewayRegistry)
        .values({
          serial: input.serial,
          claimTokenHash: hash,
          hardwareRev: input.hardwareRev ?? null,
          hwModel: input.hwModel ?? null,
          batchId: input.batchId ?? null,
          notes: input.notes ?? null,
        })
        .returning();
      if (!row) throw new Error('insert returned no row');
      this.log.log(`registered serial=${input.serial}`);
      return row as unknown as GatewayRegistry;
    } catch (err) {
      if (hasPgCode(err, '23505')) {
        throw new ConflictException(`serial ${input.serial} already registered`);
      }
      throw err;
    }
  }

  /**
   * Look up the registry entry by serial. Returns null when the serial
   * isn't registered — caller decides between 404 vs "factory not yet
   * shipped to cloud" semantics.
   */
  async get(serial: string): Promise<GatewayRegistry | null> {
    const [row] = await this.db
      .select()
      .from(gatewayRegistry)
      .where(eq(gatewayRegistry.serial, serial))
      .limit(1);
    return (row as unknown as GatewayRegistry | undefined) ?? null;
  }

  /**
   * Verify a plaintext claim token against the registry hash. Throws
   * with the right HTTP status (404 / 403) so callers can pass the
   * exception straight through. Honours the `disabled_at` kill-switch.
   */
  async verifyToken(serial: string, plaintextToken: string): Promise<GatewayRegistry> {
    const row = await this.get(serial);
    if (!row) throw new NotFoundException(`serial ${serial} not registered`);
    if (row.disabledAt) {
      throw new ForbiddenException(`serial ${serial} is disabled`);
    }
    if (!this.claims.verify(plaintextToken, row.claimTokenHash)) {
      throw new ForbiddenException('invalid claim token');
    }
    return row;
  }

  /**
   * Soft-disable a serial. Used for lost-in-transit / theft / RMA cases —
   * blocks any future claim or enrol attempts on this serial without
   * deleting the row (which would lose the audit trail).
   */
  async disable(serial: string, reason: string): Promise<GatewayRegistry> {
    const [row] = await this.db
      .update(gatewayRegistry)
      .set({ disabledAt: new Date(), disabledReason: reason })
      .where(eq(gatewayRegistry.serial, serial))
      .returning();
    if (!row) throw new NotFoundException(`serial ${serial} not registered`);
    this.log.log(`disabled serial=${serial} reason=${reason}`);
    return row as unknown as GatewayRegistry;
  }

  async enable(serial: string): Promise<GatewayRegistry> {
    const [row] = await this.db
      .update(gatewayRegistry)
      .set({ disabledAt: null, disabledReason: null })
      .where(eq(gatewayRegistry.serial, serial))
      .returning();
    if (!row) throw new NotFoundException(`serial ${serial} not registered`);
    this.log.log(`enabled serial=${serial}`);
    return row as unknown as GatewayRegistry;
  }

  /** List every entry, newest manufacturing batch first. */
  list(): Promise<GatewayRegistry[]> {
    return this.db
      .select()
      .from(gatewayRegistry)
      .orderBy(
        desc(gatewayRegistry.manufacturedAt),
        asc(gatewayRegistry.serial),
      ) as unknown as Promise<GatewayRegistry[]>;
  }
}

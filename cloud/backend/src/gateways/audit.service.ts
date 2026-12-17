// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { GatewayAudit, GatewayAuditEvent } from '@opennrplus/shared';
import { and, desc, eq, inArray, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gatewayAudit } from '../db/schema/gateway-audit.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';

interface RecordInput {
  gatewayId?: string | null;
  event: GatewayAuditEvent;
  ip?: string | null;
  certFp?: string | null;
  detail?: Record<string, unknown>;
}

@Injectable()
export class GatewayAuditService {
  private readonly log = new Logger('GatewayAudit');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  async record(input: RecordInput): Promise<void> {
    try {
      const [row] = await this.db
        .insert(gatewayAudit)
        .values({
          gatewayId: input.gatewayId ?? null,
          event: input.event,
          ip: input.ip ?? null,
          certFp: input.certFp ?? null,
          // sql`...::jsonb` keeps Drizzle from quoting the object as text.
          detail: sql`${JSON.stringify(input.detail ?? {})}::jsonb`,
        })
        .returning();
      if (row) this.realtime.publishGatewayAudit(row as unknown as GatewayAudit);
    } catch (err) {
      // An audit failure must never break the calling flow, but it must be loud.
      this.log.warn(`failed to record ${input.event}: ${(err as Error).message}`);
    }
  }

  list(gatewayId: string, limit = 200) {
    return this.db
      .select()
      .from(gatewayAudit)
      .where(eq(gatewayAudit.gatewayId, gatewayId))
      .orderBy(desc(gatewayAudit.ts))
      .limit(limit);
  }

  /** Latest `online` / `offline` of a gateway, or null; keeps the offline sweep idempotent. */
  async lastLivenessEvent(gatewayId: string): Promise<'online' | 'offline' | null> {
    const [row] = await this.db
      .select({ event: gatewayAudit.event })
      .from(gatewayAudit)
      .where(
        and(
          eq(gatewayAudit.gatewayId, gatewayId),
          inArray(gatewayAudit.event, ['online', 'offline']),
        ),
      )
      .orderBy(desc(gatewayAudit.ts))
      .limit(1);
    if (!row) return null;
    return row.event === 'online' ? 'online' : 'offline';
  }
}

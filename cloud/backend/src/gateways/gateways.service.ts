// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  Inject,
  Injectable,
  Logger,
  NotFoundException,
  type OnModuleDestroy,
  type OnModuleInit,
} from '@nestjs/common';
import {
  GATEWAY_ONLINE_THRESHOLD_MS,
  type Gateway,
  hwModelMismatch,
  type ReorderGatewaysInput,
  type UpdateGatewayInput,
} from '@opennrplus/shared';
import { and, asc, eq, isNotNull, lt } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type GatewayRow, gateways } from '../db/schema/gateways.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { clearRecordHolder } from '../nodes/join-record.holder.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { GatewayAuditService } from './audit.service.js';
import { type NetworkParams, NetworkService } from './network.service.js';
import { RevocationService } from './revocation.service.js';

/**
 * What happens to a gateway that others act on (the network configuration
 * is published at both, plan 2.4). Set by the module that acts; one.
 */
export interface GatewayLifecycleListener {
  enrolled(gatewayId: string): Promise<void> | void;
  online(gatewayId: string): Promise<void> | void;
}

@Injectable()
export class GatewaysService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('GatewaysService');
  private livenessTimer: NodeJS.Timeout | null = null;
  private readonly lifecycle: GatewayLifecycleListener[] = [];

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RevocationService) private readonly revocations: RevocationService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
  ) {}

  /** Whoever has something for a gateway that was added or came online. */
  addLifecycleListener(l: GatewayLifecycleListener): void {
    this.lifecycle.push(l);
  }

  /** A listener's failure is logged, never the caller's. */
  private async tell(event: keyof GatewayLifecycleListener, gatewayId: string): Promise<void> {
    for (const l of this.lifecycle) {
      try {
        await l[event](gatewayId);
      } catch (err) {
        this.log.error(`${event} listener for gateway=${gatewayId}: ${(err as Error).message}`);
      }
    }
  }

  private broadcastUpdate(row: GatewayRow): void {
    // Drizzle returns Dates; the shared schema coerces them, same over JSON.
    this.realtime.publishGatewayUpdate(row as unknown as Gateway);
  }

  onModuleInit(): void {
    // Offline sweep every 30 s: half the heartbeat interval, so an `offline`
    // lands at most ~30 s past the threshold.
    this.livenessTimer = setInterval(() => {
      this.detectOfflineTransitions().catch((err) =>
        this.log.warn(`offline sweep failed: ${(err as Error).message}`),
      );
    }, 30_000);
    this.livenessTimer.unref?.();
  }

  onModuleDestroy(): void {
    if (this.livenessTimer) clearInterval(this.livenessTimer);
    this.livenessTimer = null;
  }

  list() {
    return this.db.select().from(gateways).orderBy(asc(gateways.sortOrder), asc(gateways.code));
  }

  async get(id: string) {
    const [row] = await this.db.select().from(gateways).where(eq(gateways.id, id)).limit(1);
    if (!row) throw new NotFoundException(`gateway ${id} not found`);
    return row;
  }

  /**
   * After a gateway got its certificate (adding.service.ts): its
   * place in the network — keys, its Long RD ID — and the word to the
   * listeners, which publish its NetworkConfig. A failure here does not
   * undo the certificate: the gateway's next hello tries again.
   */
  async bring(gatewayId: string): Promise<(NetworkParams & { gatewayLongRdId: number }) | null> {
    let net: NetworkParams | null = null;
    try {
      net = await this.network.getOrAllocate();
    } catch (err) {
      this.log.error(
        `network keys unavailable for gateway=${gatewayId}: ${(err as Error).message}`,
      );
    }
    // 0 on the wire = none.
    let gatewayLongRdId: number | null = null;
    if (net) {
      try {
        gatewayLongRdId = await this.network.gatewayLongRdId(gatewayId);
        if (gatewayLongRdId == null) {
          this.log.error(`no Long RD ID left for gateway=${gatewayId}; enrolled without one`);
        }
      } catch (err) {
        this.log.error(
          `Long RD ID allocation failed for gateway=${gatewayId}: ${(err as Error).message}`,
        );
      }
    }
    if (!net || gatewayLongRdId == null) return null;
    await this.tell('enrolled', gatewayId);
    return { ...net, gatewayLongRdId };
  }

  /** A row changed outside this service (added as found, replaced). */
  announce(row: GatewayRow): void {
    this.broadcastUpdate(row);
  }

  /** Lookup by cert fingerprint, for the ingress identity check. */
  async byFingerprint(fingerprint: string) {
    const [row] = await this.db
      .select()
      .from(gateways)
      .where(eq(gateways.certFingerprint, fingerprint))
      .limit(1);
    return row ?? null;
  }

  async update(id: string, input: UpdateGatewayInput) {
    const patch: Partial<typeof gateways.$inferInsert> = { updatedAt: new Date() };
    if (input.name !== undefined) patch.name = input.name;
    if (input.description !== undefined) patch.description = input.description;
    if (input.color !== undefined) patch.color = input.color;
    const [row] = await this.db.update(gateways).set(patch).where(eq(gateways.id, id)).returning();
    if (!row) throw new NotFoundException(`gateway ${id} not found`);
    this.broadcastUpdate(row);
    return row;
  }

  /**
   * Release: its certificate revoked — the broker cuts it off and refuses
   * it from then on —, what the cloud left retained for it at the broker
   * cleared (the network's keys are in there), the row deleted. The
   * gateway says hello again and is found like a new one; it then asks
   * for its nodes' join records. Audited as `released`.
   */
  async remove(id: string, actorUserId: string) {
    const target = await this.get(id);
    await this.revocations.revoke(target, 'released');
    await this.audit.record({
      gatewayId: id,
      event: 'released',
      certFp: target.certFingerprint,
      detail: { code: target.code, key: target.keyFingerprint, actorUserId },
    });
    const [row] = await this.db
      .delete(gateways)
      .where(eq(gateways.id, id))
      .returning({ id: gateways.id });
    if (!row) throw new NotFoundException(`gateway ${id} not found`);
    // After the row: nothing publishes for it again.
    this.publisher.clearRetained(target.code);
    this.realtime.publishGatewayRemove(id);
    // Its nodes' join records stay, without a holder (plan 2.9).
    await clearRecordHolder(this.db, target.code);
  }

  async reorder(input: ReorderGatewaysInput) {
    const existing = await this.db.select({ id: gateways.id }).from(gateways);
    const existingIds = new Set(existing.map((r) => r.id));
    if (input.ids.length !== existingIds.size) {
      throw new BadRequestException(
        `reorder id count ${input.ids.length} does not match gateways ${existingIds.size}`,
      );
    }
    for (const gid of input.ids) {
      if (!existingIds.has(gid)) throw new BadRequestException(`reorder id ${gid} not a gateway`);
    }
    await this.db.transaction(async (tx) => {
      for (let i = 0; i < input.ids.length; i++) {
        await tx
          .update(gateways)
          .set({ sortOrder: i, updatedAt: new Date() })
          .where(eq(gateways.id, input.ids[i]!));
      }
    });
  }

  /**
   * Apply a gw/status heartbeat to the gateway's row (the ingress has
   * resolved the code to a row already). Records `online` after a gap past
   * the liveness threshold and `hw_model_mismatch` on a change of the
   * reported model that contradicts the registered one.
   */
  async applyStatus(input: {
    id: string;
    firmware?: string;
    uptimeSec?: number;
    nodeCount?: number;
    meshDepth?: number;
    region?: string;
    // gw/status.hw_model; 0 = unset.
    hwModel?: number;
    // Joining (plan 3.4d2): seconds left, 0 closed, -1 until closed.
    joiningLeftSec?: number;
    joiningHow?: string | null;
    lastSeenAt: Date;
    reportedAt: Date;
  }) {
    const [prev] = await this.db
      .select({ lastSeenAt: gateways.lastSeenAt, reportedHwModel: gateways.reportedHwModel })
      .from(gateways)
      .where(eq(gateways.id, input.id))
      .limit(1);
    if (!prev) return;

    const [updated] = await this.db
      .update(gateways)
      .set({
        ...(input.firmware != null ? { firmware: input.firmware } : {}),
        ...(input.region != null ? { region: input.region } : {}),
        uptimeSec: input.uptimeSec ?? null,
        nodeCount: input.nodeCount ?? null,
        meshDepth: input.meshDepth ?? null,
        reportedHwModel: input.hwModel ?? null,
        joiningLeftSec: input.joiningLeftSec ?? null,
        joiningHow: input.joiningHow ?? null,
        lastSeenAt: input.lastSeenAt,
        reportedAt: input.reportedAt,
        updatedAt: new Date(),
      })
      .where(eq(gateways.id, input.id))
      .returning();
    if (!updated) return;
    this.broadcastUpdate(updated);

    const gapMs = prev.lastSeenAt ? input.lastSeenAt.getTime() - prev.lastSeenAt.getTime() : null;
    if (gapMs == null || gapMs >= GATEWAY_ONLINE_THRESHOLD_MS) {
      await this.audit.record({
        gatewayId: input.id,
        event: 'online',
        detail: gapMs != null ? { gapMs } : { firstSeen: true },
      });
      await this.tell('online', input.id);
    }

    const reported = input.hwModel ?? 0;
    if (hwModelMismatch(reported, updated.hwModel) && reported !== (prev.reportedHwModel ?? 0)) {
      await this.audit.record({
        gatewayId: input.id,
        event: 'hw_model_mismatch',
        detail: { reported, expected: updated.hwModel },
      });
    }
  }

  /** One `offline` per transition: only when the latest liveness event isn't one already. */
  private async detectOfflineTransitions(): Promise<void> {
    const cutoff = new Date(Date.now() - GATEWAY_ONLINE_THRESHOLD_MS);
    const stale = await this.db
      .select({ id: gateways.id, lastSeenAt: gateways.lastSeenAt })
      .from(gateways)
      .where(and(isNotNull(gateways.lastSeenAt), lt(gateways.lastSeenAt, cutoff)));
    for (const row of stale) {
      if ((await this.audit.lastLivenessEvent(row.id)) === 'offline') continue;
      await this.audit.record({
        gatewayId: row.id,
        event: 'offline',
        detail: row.lastSeenAt ? { lastSeenAt: row.lastSeenAt.toISOString() } : {},
      });
    }
  }
}

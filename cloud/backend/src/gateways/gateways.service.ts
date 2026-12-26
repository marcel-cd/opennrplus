// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  ConflictException,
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
import { NetworkService } from './network.service.js';
import { followersOf } from './network-followers.js';
import { RevocationService } from './revocation.service.js';

/**
 * What happens to a gateway that others act on (the network configuration
 * is published at both). Set by the module that acts; one.
 */
export interface GatewayLifecycleListener {
  enrolled(gatewayId: string): Promise<void> | void;
  online(gatewayId: string): Promise<void> | void;
  /** It stopped being heard (the offline sweep). */
  offline?(gatewayId: string): Promise<void> | void;
}

/** A gateway's row is stamped by what passes through it at most this often. */
const HEARD_EVERY_MS = 30_000;

@Injectable()
export class GatewaysService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('GatewaysService');
  private livenessTimer: NodeJS.Timeout | null = null;
  private readonly lifecycle: GatewayLifecycleListener[] = [];
  /** When each gateway's row was last stamped (ms), by a status or by `heard`. */
  private readonly heardAt = new Map<string, number>();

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
        await l[event]?.(gatewayId);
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
   * After a gateway got its certificate (adding.service.ts): the word to
   * the listeners, which publish its NetworkConfig (by its role, J3) and
   * its roster. A failure there does not undo the certificate.
   */
  async bring(gatewayId: string): Promise<void> {
    await this.tell('enrolled', gatewayId);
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
   * it from then on —, what is retained for it at the broker cleared (the
   * network's keys are in there), the row deleted. The gateway that runs
   * the network takes it along (J3): the network row is emptied. The
   * gateway says hello again and is found like a new one; it then asks
   * for its nodes' join records. Audited as `released`.
   */
  async remove(id: string, actorUserId: string) {
    const target = await this.get(id);
    // Its followers run its network: without it they would run it on with
    // nobody to change its keys (K2). They go first, or its board is replaced.
    const { count: followers } = await followersOf(this.db, id);
    if (followers > 0) {
      throw new ConflictException(
        `${target.code} runs the network that ${followers} other gateway(s) follow: remove them first, or replace its board`,
      );
    }
    await this.revocations.revoke(target, 'released');
    const owner = await this.network.ownerLeft(id);
    await this.audit.record({
      gatewayId: id,
      event: 'released',
      certFp: target.certFingerprint,
      detail: { code: target.code, key: target.keyFingerprint, actorUserId, owner },
    });
    const [row] = await this.db
      .delete(gateways)
      .where(eq(gateways.id, id))
      .returning({ id: gateways.id });
    if (!row) throw new NotFoundException(`gateway ${id} not found`);
    // After the row: nothing publishes for it again.
    this.publisher.clearRetained(target.code);
    this.realtime.publishGatewayRemove(id);
    // Its nodes' join records stay, without a holder.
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
    // gw/status.radio_firmware; absent: the last one stays.
    radioFirmware?: string;
    uptimeSec?: number;
    nodeCount?: number;
    meshDepth?: number;
    region?: string;
    // gw/status.hw_model; 0 = unset.
    hwModel?: number;
    // Joining: seconds left, 0 closed, -1 until closed.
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
        ...(input.radioFirmware != null ? { radioFirmware: input.radioFirmware } : {}),
        ...(input.region != null ? { region: input.region } : {}),
        uptimeSec: input.uptimeSec ?? null,
        nodeCount: input.nodeCount ?? null,
        meshDepth: input.meshDepth ?? null,
        reportedHwModel: input.hwModel ?? null,
        joiningLeftSec: input.joiningLeftSec ?? null,
        joiningHow: input.joiningHow ?? null,
        lastSeenAt: input.lastSeenAt,
        waitsWithNodes: null, // it has accepted this cloud
        reportedAt: input.reportedAt,
        updatedAt: new Date(),
      })
      .where(eq(gateways.id, input.id))
      .returning();
    if (!updated) return;
    this.broadcastUpdate(updated);

    this.heardAt.set(input.id, input.lastSeenAt.getTime());
    await this.cameBack(input.id, prev.lastSeenAt, input.lastSeenAt);

    const reported = input.hwModel ?? 0;
    if (hwModelMismatch(reported, updated.hwModel) && reported !== (prev.reportedHwModel ?? 0)) {
      await this.audit.record({
        gatewayId: input.id,
        event: 'hw_model_mismatch',
        detail: { reported, expected: updated.hwModel },
      });
    }
  }

  /**
   * Any message that passed the gateway's check proves it is there: a
   * node's data came through it. Stamps the row as a status does, at most
   * every HEARD_EVERY_MS, so a gateway is never offline while it delivers.
   */
  async heard(id: string): Promise<void> {
    const now = new Date();
    if (now.getTime() - (this.heardAt.get(id) ?? 0) < HEARD_EVERY_MS) return;
    this.heardAt.set(id, now.getTime());
    const [prev] = await this.db
      .select({ lastSeenAt: gateways.lastSeenAt })
      .from(gateways)
      .where(eq(gateways.id, id))
      .limit(1);
    if (!prev) return;
    const [updated] = await this.db
      .update(gateways)
      .set({ lastSeenAt: now, waitsWithNodes: null, updatedAt: now })
      .where(eq(gateways.id, id))
      .returning();
    if (!updated) return;
    this.broadcastUpdate(updated);
    await this.cameBack(id, prev.lastSeenAt, now);
  }

  /** `online` after a gap past the liveness threshold, and the word to the listeners. */
  private async cameBack(id: string, before: Date | null, now: Date): Promise<void> {
    const gapMs = before ? now.getTime() - before.getTime() : null;
    if (gapMs != null && gapMs < GATEWAY_ONLINE_THRESHOLD_MS) return;
    await this.audit.record({
      gatewayId: id,
      event: 'online',
      detail: gapMs != null ? { gapMs } : { firstSeen: true },
    });
    await this.tell('online', id);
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
      await this.tell('offline', row.id);
    }
  }
}

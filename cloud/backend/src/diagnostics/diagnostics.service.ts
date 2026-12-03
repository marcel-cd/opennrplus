// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import type { DiagnosticsState } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import { eq, isNotNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { network } from '../db/schema/network.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { registryDeviceCode } from '../nodes/registry-code.js';
import { DIAG_KEEP_DAYS, DiagnosticsStoreService } from './diagnostics-store.service.js';

/** A device silent this long after its command (or its last section) is told again. */
const SLACK_MS = 30_000;

interface Window {
  until: Date;
  intervalS: number;
  startedAt: Date;
}

/**
 * Diagnostics on command (plan 6.2, decided by the user 2026-12-02: the
 * complete network, periodically, kept 7 days). The window lives in the
 * network row; on a start every enrolled gateway gets a DiagCommand on
 * tb/<gw>/diag/cmd and every joined node one through its gateway (as the
 * LED). A gateway or node heard from while it runs that has had none, or
 * has sent no section for two intervals since, is told again with the time
 * left — one that was off the air, or restarted, comes back in.
 */
@Injectable()
export class DiagnosticsService implements OnModuleInit {
  private readonly log = new Logger('Diagnostics');
  private window: Window | null = null;
  private readonly told = new Map<string, number>();
  private readonly heard = new Map<string, number>();

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(DiagnosticsStoreService) private readonly store: DiagnosticsStoreService,
  ) {}

  async onModuleInit(): Promise<void> {
    const [row] = await this.db
      .select({ until: network.diagUntil, iv: network.diagIntervalS, at: network.diagStartedAt })
      .from(network)
      .limit(1);
    if (row?.until && row.iv && row.at) {
      this.window = { until: row.until, intervalS: row.iv, startedAt: row.at };
    }
  }

  /** `seconds` 0: off. */
  async start(seconds: number, intervalS: number, actorUserId: string): Promise<void> {
    const now = new Date();
    const w =
      seconds === 0
        ? null
        : { until: new Date(now.getTime() + seconds * 1000), intervalS, startedAt: now };
    await this.db
      .update(network)
      .set({
        diagUntil: w?.until ?? null,
        diagIntervalS: w?.intervalS ?? null,
        diagStartedAt: w?.startedAt ?? null,
        updatedAt: now,
      })
      .where(eq(network.singleton, 1));
    this.window = w;
    this.told.clear();
    this.heard.clear();
    for (const g of await this.gateways()) this.tellGateway(g.id, g.code, seconds, intervalS);
    for (const d of await this.nodes())
      this.tellNode(d.id, d.gatewayCode, d.eui64Hex, seconds, intervalS);
    await this.audit.record({
      gatewayId: null,
      event: w ? 'diagnostics_started' : 'diagnostics_stopped',
      detail: { seconds, intervalS, actorUserId },
    });
    this.log.log(w ? `diagnostics on for ${seconds} s, every ${intervalS} s` : 'diagnostics off');
  }

  /** The window while it runs. */
  active(): Window | null {
    return this.window && this.window.until.getTime() > Date.now() ? this.window : null;
  }

  async state(): Promise<DiagnosticsState> {
    const w = this.window;
    const c = w
      ? await this.store.counts(w.startedAt)
      : { sections: { node: 0, radio: 0, host: 0 }, devices: 0 };
    return {
      active: this.active() !== null,
      until: w?.until ?? null,
      intervalS: w?.intervalS ?? null,
      startedAt: w?.startedAt ?? null,
      ...c,
      keepDays: DIAG_KEEP_DAYS,
    };
  }

  /** A section came in from a gateway or a node. */
  heardFrom(kind: 'gw' | 'dev', id: string): void {
    this.heard.set(`${kind}:${id}`, Date.now());
  }

  /** A gateway's status: tell it if it needs it (see the class). */
  seenGateway(id: string, code: string): void {
    const left = this.due(`gw:${id}`);
    if (left > 0 && this.window) this.tellGateway(id, code, left, this.window.intervalS);
  }

  /** A node's uplink through `gatewayCode`: tell it if it needs it. */
  seenNode(deviceId: string, gatewayCode: string, eui64Hex: string): void {
    const left = this.due(`dev:${deviceId}`);
    if (left > 0 && this.window)
      this.tellNode(deviceId, gatewayCode, eui64Hex, left, this.window.intervalS);
  }

  /** Seconds left if `key` must be told now, else 0. */
  private due(key: string): number {
    const w = this.active();
    if (!w) return 0;
    const now = Date.now();
    const sent = this.told.get(key);
    const ref = Math.max(sent ?? 0, this.heard.get(key) ?? 0);
    if (sent !== undefined && now - ref < 2 * w.intervalS * 1000 + SLACK_MS) return 0;
    return Math.max(0, Math.ceil((w.until.getTime() - now) / 1000));
  }

  private tellGateway(id: string, code: string, seconds: number, intervalS: number): void {
    this.publisher.publishDiagCommand(code, seconds, intervalS);
    this.told.set(`gw:${id}`, Date.now());
  }

  private tellNode(
    id: string,
    gatewayCode: string,
    eui64Hex: string,
    seconds: number,
    intervalS: number,
  ): void {
    const envelope = onrp.mesh.Envelope.encode({ onrpDiagCmd: { seconds, intervalS } }).finish();
    this.publisher.publishDeviceCommand(gatewayCode, eui64Hex, envelope);
    this.told.set(`dev:${id}`, Date.now());
  }

  private gateways() {
    return this.db
      .select({ id: gateways.id, code: gateways.code })
      .from(gateways)
      .where(isNotNull(gateways.enrolledAt));
  }

  private async nodes() {
    const rows = await this.db
      .select({ id: devices.id, eui64: nodeRegistry.eui64, gatewayCode: gateways.code })
      .from(devices)
      .innerJoin(nodeRegistry, eq(registryDeviceCode, devices.code))
      .innerJoin(gateways, eq(gateways.id, nodeRegistry.admittedByGatewayId));
    return rows.map((r) => ({ ...r, eui64Hex: Buffer.from(r.eui64).toString('hex') }));
  }
}

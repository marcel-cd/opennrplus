// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable } from '@nestjs/common';
import { onrp } from '@opennrplus/shared/proto';
import { eq, isNotNull, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { registryDeviceCode } from '../nodes/registry-code.js';

/**
 * On is a DiagCommand for LEASE_S, told again every RENEW_MS while on: a
 * device whose Off got lost, or whose cloud is gone, stops by itself
 * within the hour, so no device keeps reporting for nothing
 * (the UI shows only On / Off). The wire is unchanged: DiagCommand's
 * `seconds`, 0 = off (doc/stack/diagnostics.org).
 */
export const LEASE_S = 3600;
export const RENEW_MS = 30 * 60 * 1000;
/** Silent this long past two intervals: told again (off the air, restarted). */
const SLACK_MS = 30_000;
/** A device still reporting while off is told Off at most this often. */
const OFF_AGAIN_MS = 60_000;

@Injectable()
export class DiagTell {
  private readonly told = new Map<string, number>();
  private readonly heardAt = new Map<string, number>();

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
  ) {}

  /** Every enrolled gateway and every joined node, at once. */
  async all(on: boolean, intervalS: number): Promise<void> {
    this.told.clear();
    this.heardAt.clear();
    for (const g of await this.gateways()) this.gateway(g.id, g.code, on, intervalS);
    for (const d of await this.nodes()) this.node(d.id, d.gatewayCode, d.eui64Hex, on, intervalS);
  }

  heard(key: string): void {
    this.heardAt.set(key, Date.now());
  }

  gatewayIfDue(id: string, code: string, intervalS: number): void {
    if (this.due(`gw:${id}`, intervalS)) this.gateway(id, code, true, intervalS);
  }

  nodeIfDue(id: string, gatewayCode: string, eui64Hex: string, intervalS: number): void {
    if (this.due(`dev:${id}`, intervalS)) this.node(id, gatewayCode, eui64Hex, true, intervalS);
  }

  gateway(id: string, code: string, on: boolean, intervalS: number): void {
    if (!on && this.recent(`gw:${id}`)) return;
    this.publisher.publishDiagCommand(code, on ? LEASE_S : 0, intervalS);
    this.told.set(`gw:${id}`, Date.now());
  }

  node(id: string, gatewayCode: string, eui64Hex: string, on: boolean, intervalS: number): void {
    if (!on && this.recent(`dev:${id}`)) return;
    const seconds = on ? LEASE_S : 0;
    const envelope = onrp.mesh.Envelope.encode({ onrpDiagCmd: { seconds, intervalS } }).finish();
    this.publisher.publishDeviceCommand(gatewayCode, eui64Hex, envelope);
    this.told.set(`dev:${id}`, Date.now());
  }

  /** Never told, the lease half gone, or silent for two intervals. */
  private due(key: string, intervalS: number): boolean {
    const sent = this.told.get(key);
    if (sent === undefined) return true;
    const now = Date.now();
    if (now - sent > RENEW_MS) return true;
    const ref = Math.max(sent, this.heardAt.get(key) ?? 0);
    return now - ref > 2 * intervalS * 1000 + SLACK_MS;
  }

  private recent(key: string): boolean {
    const sent = this.told.get(key);
    return sent !== undefined && Date.now() - sent < OFF_AGAIN_MS;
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
      // Through the gateway its last report came by; before the first one,
      // the gateway that admitted it.
      .innerJoin(
        gateways,
        eq(
          gateways.id,
          sql`coalesce(${devices.servedByGatewayId}, ${nodeRegistry.admittedByGatewayId})`,
        ),
      );
    return rows.map((r) => ({ ...r, eui64Hex: Buffer.from(r.eui64).toString('hex') }));
  }
}

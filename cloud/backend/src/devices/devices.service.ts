// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { ConflictException, Inject, Injectable, Logger, NotFoundException } from '@nestjs/common';
import type { Device, UpdateDeviceInput } from '@opennrplus/shared';
import { and, asc, eq, isNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type DeviceRow, devices } from '../db/schema/devices.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { MqttIngressService } from '../ingress/mqtt-ingress.service.js';
import { RekeyService } from '../network/rekey.service.js';
import { NO_JOIN_RECORD } from '../nodes/join-record.rules.js';
import { registryDeviceCode } from '../nodes/registry-code.js';
import { RosterService } from '../nodes/roster.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { toDevice } from './device-view.js';

@Injectable()
export class DevicesService {
  private readonly log = new Logger('DevicesService');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(RosterService) private readonly roster: RosterService,
    @Inject(MqttIngressService) private readonly ingress: MqttIngressService,
    @Inject(RekeyService) private readonly rekey: RekeyService,
  ) {}

  async list(): Promise<Device[]> {
    const rows = await this.withAdmitter()
      .where(isNull(devices.releasedAt))
      .orderBy(asc(devices.code));
    return rows.map((r) => toDevice(r.d, r.admittedBy));
  }

  async get(id: string): Promise<Device> {
    const [row] = await this.withAdmitter()
      .where(and(eq(devices.id, id), isNull(devices.releasedAt)))
      .limit(1);
    if (!row) throw new NotFoundException(`device ${id} not found`);
    return toDevice(row.d, row.admittedBy);
  }

  /** Each device with the gateway that admitted it: where its data comes through before its first report. */
  private withAdmitter() {
    return this.db
      .select({ d: devices, admittedBy: nodeRegistry.admittedByGatewayId })
      .from(devices)
      .leftJoin(nodeRegistry, eq(registryDeviceCode, devices.code));
  }

  async update(id: string, input: UpdateDeviceInput): Promise<Device> {
    const [row] = await this.db
      .update(devices)
      .set({ ...input, updatedAt: new Date() })
      .where(and(eq(devices.id, id), isNull(devices.releasedAt)))
      .returning();
    if (!row) throw new NotFoundException(`device ${id} not found`);
    const device = toDevice(row);
    this.realtime.publishDeviceUpdate(device);
    return device;
  }

  /**
   * "Delete device": release the node from the network. Its registry row
   * goes back to unclaimed (a rejoin needs a decision again), its Long RD
   * ID is retired, the record of its join deleted (plan 2.9), and the
   * roster without it goes to the gateways. The devices row stays for its
   * telemetry. A joined node took the network's MAC keys: they change (K2,
   * plan 5.5), and it loses the network at the switch.
   */
  async remove(id: string, actorUserId: string): Promise<void> {
    const device = await this.requireRow(id);
    const [registry] = await this.db
      .select({ eui64: nodeRegistry.eui64, claimState: nodeRegistry.claimState })
      .from(nodeRegistry)
      .where(eq(registryDeviceCode, device.code))
      .limit(1);
    if (!registry) {
      // No registry entry: just drop the row.
      await this.db.delete(devices).where(eq(devices.id, id));
      this.realtime.publishDeviceRemove(id);
      return;
    }

    const now = new Date();
    await this.db.transaction(async (tx) => {
      const [released] = await tx
        .update(devices)
        .set({ releasedAt: now, updatedAt: now })
        // Two concurrent releases must not both run.
        .where(and(eq(devices.id, id), isNull(devices.releasedAt)))
        .returning({ id: devices.id });
      if (!released) throw new ConflictException(`device ${id} is already released`);
      await tx
        .update(nodeRegistry)
        .set({
          claimState: 'unclaimed',
          adminApproved: false,
          blockedReason: null,
          // Retired, never handed out again; a rejoin gets a new one.
          longRdId: null,
          // The record of its join goes with it (plan 2.9): a rejoin makes a new one.
          ...NO_JOIN_RECORD,
          claimStateChangedAt: now,
          updatedAt: now,
        })
        .where(eq(nodeRegistry.eui64, registry.eui64));
    });

    await this.audit.record({
      gatewayId: null,
      event: 'node_released',
      detail: {
        serial: device.code,
        deviceId: id,
        actorUserId,
        previousClaimState: registry.claimState,
      },
    });
    this.realtime.publishDeviceRemove(id);
    this.ingress.forgetDevice(Buffer.from(registry.eui64).toString('hex'));
    await this.roster.publishNetworkRoster();
    this.log.log(`released node ${device.code} (device ${id}) by ${actorUserId}`);
    if (registry.claimState === 'committed') {
      await this.rekey.start(`node ${device.code} released`, actorUserId);
    }
  }

  private async requireRow(id: string): Promise<DeviceRow> {
    const [row] = await this.db
      .select()
      .from(devices)
      .where(and(eq(devices.id, id), isNull(devices.releasedAt)))
      .limit(1);
    if (!row) throw new NotFoundException(`device ${id} not found`);
    return row;
  }
}

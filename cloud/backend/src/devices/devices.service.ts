// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { ConflictException, Inject, Injectable, Logger, NotFoundException } from '@nestjs/common';
import type { Device, UpdateDeviceInput } from '@opennrplus/shared';
import { and, asc, desc, eq, isNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { deviceTelemetry } from '../db/schema/device-telemetry.js';
import { type DeviceRow, devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { MqttIngressService } from '../ingress/mqtt-ingress.service.js';
import { JrcService } from '../jrc/jrc.service.js';
import { JrcMgmtService } from '../jrc/jrc-mgmt.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';

@Injectable()
export class DevicesService {
  private readonly log = new Logger('DevicesService');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(JrcService) private readonly jrc: JrcService,
    @Inject(JrcMgmtService) private readonly jrcMgmt: JrcMgmtService,
    @Inject(MqttIngressService) private readonly ingress: MqttIngressService,
  ) {}

  async list(): Promise<Device[]> {
    const rows = await this.db
      .select()
      .from(devices)
      .where(isNull(devices.releasedAt))
      .orderBy(asc(devices.code));
    return rows.map(toDevice);
  }

  async get(id: string): Promise<Device> {
    return toDevice(await this.requireRow(id));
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
   * goes back to unclaimed (a rejoin needs the operator's approval again),
   * its short address is retired, and the node is told end to end to drop
   * its keys (UNPROVISION). The devices row stays for its telemetry; the
   * PSK_JRC and OSCORE counters stay, so no PIV is ever reused.
   */
  async remove(id: string, actorUserId: string): Promise<void> {
    const device = await this.requireRow(id);
    const [registry] = await this.db
      .select({
        eui64: nodeRegistry.eui64,
        claimState: nodeRegistry.claimState,
        shortAddr: nodeRegistry.shortAddr,
      })
      .from(nodeRegistry)
      .where(eq(nodeRegistry.serial, device.code))
      .limit(1);
    if (!registry) {
      // No registry entry, nothing to unprovision: just drop the row.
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
          shortAddr: null,
          claimStateChangedAt: now,
          updatedAt: now,
        })
        .where(eq(nodeRegistry.serial, device.code));
    });

    const euiHex = Buffer.from(registry.eui64).toString('hex');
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
    this.ingress.forgetDevice(euiHex);
    await this.jrcMgmt.requestUnprovision({
      serial: device.code,
      eui64: new Uint8Array(registry.eui64),
      actorUserId,
      // Logged by the node; the wire caps it at 32 bytes.
      reason: 'released',
      shortAddr: registry.shortAddr,
      fallbackGatewayCode: await this.lastGateway(id),
    });
    // After queueing: the roster keeps the node under its old address until
    // the UNPROVISION is answered, since the gateway addresses it by that.
    await this.jrc.publishNetworkRoster();
    this.log.log(`released node ${device.code} (device ${id}) by ${actorUserId}`);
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

  /** Gateway of the node's latest status report — a send hint until it is heard again. */
  private async lastGateway(deviceId: string): Promise<string | null> {
    const [row] = await this.db
      .select({ code: gateways.code })
      .from(deviceTelemetry)
      .innerJoin(gateways, eq(gateways.id, deviceTelemetry.gatewayId))
      .where(eq(deviceTelemetry.deviceId, deviceId))
      .orderBy(desc(deviceTelemetry.ts))
      .limit(1);
    return row?.code ?? null;
  }
}

function toDevice(r: DeviceRow): Device {
  return {
    id: r.id as Device['id'],
    code: r.code,
    name: r.name,
    battery: r.battery,
    signal: r.signal,
    firmware: r.firmware,
    hwModel: r.hwModel,
    lastSeenAt: r.lastSeenAt,
    reportedAt: r.reportedAt,
    txPowerToParentDbm: r.txPowerToParentDbm,
    parentPathLossDb: r.parentPathLossDb,
    ackBroadcastTxPowerDbm: r.ackBroadcastTxPowerDbm,
    createdAt: r.createdAt,
    updatedAt: r.updatedAt,
  };
}

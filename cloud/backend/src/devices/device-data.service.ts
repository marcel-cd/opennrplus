// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, NotFoundException } from '@nestjs/common';
import type { LatestReading, LedSetInput, NodeEventItem, SensorReading } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import { and, count, desc, eq, gte, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { nodeEvents, sensorReadings } from '../db/schema/sensor-readings.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { registryDeviceCode } from '../nodes/registry-code.js';

const READINGS_MAX = 2000; /* 24 h at one a minute, with room */
const EVENTS_MAX = 100;

/**
 * A device's data for the UI: its sensor readings and
 * events, and its RGB LED — an OnrpLedSet in a DeviceCommandFrame to the
 * gateway that admitted it, which sends it down (`D` frame).
 */
@Injectable()
export class DeviceDataService {
  private readonly log = new Logger('DeviceData');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  async readings(deviceId: string, hours: number): Promise<SensorReading[]> {
    const since = new Date(Date.now() - hours * 3600_000);
    const rows = await this.db
      .select()
      .from(sensorReadings)
      .where(and(eq(sensorReadings.deviceId, deviceId), gte(sensorReadings.ts, since)))
      .orderBy(desc(sensorReadings.ts))
      .limit(READINGS_MAX);
    return rows.reverse().map(toReading);
  }

  /** Every node's latest reading and its count of the last 24 h. */
  async latest(): Promise<LatestReading[]> {
    const since = new Date(Date.now() - 24 * 3600_000);
    const counts = await this.db
      .select({ deviceId: sensorReadings.deviceId, n: count() })
      .from(sensorReadings)
      .where(gte(sensorReadings.ts, since))
      .groupBy(sensorReadings.deviceId);
    const last = await this.db
      .selectDistinctOn([sensorReadings.deviceId])
      .from(sensorReadings)
      .orderBy(sensorReadings.deviceId, sql`${sensorReadings.ts} DESC`);
    const n = new Map(counts.map((c) => [c.deviceId, c.n]));
    return last.map((r) => ({
      deviceId: r.deviceId,
      reading: toReading(r),
      count24h: n.get(r.deviceId) ?? 0,
    }));
  }

  async events(deviceId: string): Promise<NodeEventItem[]> {
    const rows = await this.db
      .select({
        id: nodeEvents.id,
        ts: nodeEvents.ts,
        kind: nodeEvents.kind,
        timeKnown: nodeEvents.timeKnown,
      })
      .from(nodeEvents)
      .where(eq(nodeEvents.deviceId, deviceId))
      .orderBy(desc(nodeEvents.ts))
      .limit(EVENTS_MAX);
    return rows.map((r) => ({
      id: r.id,
      ts: r.ts,
      kind: r.kind as NodeEventItem['kind'],
      timeKnown: r.timeKnown,
    }));
  }

  async setLed(deviceId: string, led: LedSetInput, actorUserId: string): Promise<void> {
    const [row] = await this.db
      .select({ eui64: nodeRegistry.eui64, gatewayId: gateways.id, gatewayCode: gateways.code })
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
      )
      .where(eq(devices.id, deviceId))
      .limit(1);
    if (!row) throw new NotFoundException('no joined node with a gateway for this device');
    const eui64Hex = Buffer.from(row.eui64).toString('hex');
    const envelope = onrp.mesh.Envelope.encode({ onrpLedSet: led }).finish();
    // The operator's command: confirmed by the node (QoS 1, rule Q1).
    this.publisher.publishDeviceCommand(row.gatewayCode, eui64Hex, envelope, 1);
    this.log.log(`LED of ${eui64Hex} via ${row.gatewayCode}: ${led.red} ${led.green} ${led.blue}`);
    await this.audit.record({
      gatewayId: row.gatewayId,
      event: 'node_command',
      detail: { eui64: eui64Hex, command: 'led', ...led, actorUserId },
    });
  }
}

function toReading(r: typeof sensorReadings.$inferSelect): SensorReading {
  return {
    ts: r.ts,
    temperatureC: r.temperatureCc == null ? null : r.temperatureCc / 100,
    humidityPct: r.humidityCpct == null ? null : r.humidityCpct / 100,
    pressureHpa: r.pressurePa == null ? null : r.pressurePa / 100,
    gasOhm: r.gasOhm,
    batteryMv: r.batteryMv,
    charging: r.charging,
    outboxPending: r.outboxPending,
    outboxLost: r.outboxLost,
  };
}

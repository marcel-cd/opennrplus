// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { Device } from '@opennrplus/shared';
import {
  batteryPercentFromMv,
  type DecodedNodeEvent,
  type DecodedSensorReport,
} from '@opennrplus/shared/mqtt/encoding';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { nodeEvents, sensorReadings } from '../db/schema/sensor-readings.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';

/**
 * The demo node's data (plan 01 5.3 / 5.4): each sensor report a row in
 * `sensor_readings` — and the device seen, its battery from the reported
 * voltage — each button press or motion a row in `node_events`. The UI's
 * devices page's inspector follows them (cache keys `device-readings`,
 * `device-events`).
 */
@Injectable()
export class NodeDataService {
  private readonly log = new Logger('NodeData');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  async onSensor(deviceId: string, gatewayId: string, r: DecodedSensorReport): Promise<void> {
    await this.db.insert(sensorReadings).values({
      deviceId,
      gatewayId,
      temperatureCc: r.temperatureCc ?? null,
      humidityCpct: r.humidityCpct ?? null,
      pressurePa: r.pressurePa ?? null,
      gasOhm: r.gasOhm ?? null,
      batteryMv: r.batteryMv ?? null,
      charging: r.charging ?? null,
      nodeUptimeSec: r.uptimeSec,
      ts: r.ts,
    });
    const now = new Date();
    const [updated] = await this.db
      .update(devices)
      .set({
        lastSeenAt: now,
        reportedAt: r.ts,
        ...(r.batteryMv != null ? { battery: batteryPercentFromMv(r.batteryMv) } : {}),
        updatedAt: now,
      })
      .where(eq(devices.id, deviceId))
      .returning();
    if (updated) this.realtime.publishDeviceUpdate(updated as unknown as Device);
    this.realtime.publishCacheInvalidate(['device-readings', deviceId]);
  }

  async onEvent(deviceId: string, gatewayId: string, e: DecodedNodeEvent): Promise<void> {
    await this.db
      .insert(nodeEvents)
      .values({ deviceId, gatewayId, kind: e.kind, nodeUptimeSec: e.uptimeSec, ts: e.ts });
    this.log.log(`device ${deviceId}: ${e.kind}`);
    this.realtime.publishCacheInvalidate(['device-events', deviceId]);
  }
}

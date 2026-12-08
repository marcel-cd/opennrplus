// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { Device } from '@opennrplus/shared';
import {
  batteryPercentFromMv,
  type DecodedNodeEvent,
  type DecodedSensorReport,
} from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { nodeEvents, sensorReadings } from '../db/schema/sensor-readings.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { MqttPublisherService } from './mqtt-publisher.service.js';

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
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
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
      outboxPending: r.outboxPending ?? null,
      outboxLost: r.outboxLost ?? null,
      nodeUptimeSec: r.uptimeSec,
      ts: r.ts,
    });
    const now = new Date();
    const [updated] = await this.db
      .update(devices)
      .set({
        lastSeenAt: now,
        servedByGatewayId: gatewayId,
        reportedAt: r.ts,
        ...(r.batteryMv != null ? { battery: batteryPercentFromMv(r.batteryMv) } : {}),
        updatedAt: now,
      })
      .where(eq(devices.id, deviceId))
      .returning();
    if (updated) this.realtime.publishDeviceUpdate(updated as unknown as Device);
    this.realtime.publishCacheInvalidate(['device-readings', deviceId]);
  }

  /**
   * An event. One from the node's outbox (plan 4.5f, rule Q1) is taken
   * once — the node repeats it until our OnrpEventAck with its numbers
   * reached it — and confirmed every time, a repeat too (the confirmation
   * before got lost). Its time: the frame's, less the age the node gave.
   */
  async onEvent(
    deviceId: string,
    gateway: { id: string; code: string },
    eui64Hex: string,
    e: DecodedNodeEvent,
  ): Promise<void> {
    const ts = e.ageSec != null ? new Date(e.ts.getTime() - e.ageSec * 1000) : e.ts;
    const added = await this.db
      .insert(nodeEvents)
      .values({
        deviceId,
        gatewayId: gateway.id,
        kind: e.kind,
        nodeUptimeSec: e.uptimeSec,
        outboxEpoch: e.outbox?.epoch ?? null,
        outboxSeq: e.outbox?.seq ?? null,
        ts,
      })
      .onConflictDoNothing()
      .returning({ id: nodeEvents.id });
    if (e.outbox) {
      const ack = onrp.mesh.Envelope.encode({
        onrpEventAck: { outboxEpoch: e.outbox.epoch, seq: e.outbox.seq },
      }).finish();
      this.publisher.publishDeviceCommand(gateway.code, eui64Hex, ack);
    }
    if (added.length === 0) {
      this.log.debug(`device ${deviceId}: ${e.kind} ${e.outbox?.seq} again — confirmed again`);
      return;
    }
    this.log.log(`device ${deviceId}: ${e.kind}${e.outbox ? ` (event ${e.outbox.seq})` : ''}`);
    this.realtime.publishCacheInvalidate(['device-events', deviceId]);
  }
}

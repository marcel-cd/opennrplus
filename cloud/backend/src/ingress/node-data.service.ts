// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { DeviceStatusUplink, NodeInfoUplink } from '@opennrplus/shared';
import {
  batteryPercentFromMv,
  type DecodedNodeEvent,
  type DecodedSensorReport,
  type GatewayLinkContext,
} from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { deviceTelemetry } from '../db/schema/device-telemetry.js';
import { devices } from '../db/schema/devices.js';
import { nodeEvents, sensorReadings } from '../db/schema/sensor-readings.js';
import { toDevice } from '../devices/device-view.js';
import { UpdateQueueService } from '../firmware/update-queue.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { MqttPublisherService } from './mqtt-publisher.service.js';
import { eventTime, lastMessageWay, meshFromContext } from './uplink-raw.js';

/**
 * The demo node's data: each sensor report a row in
 * `sensor_readings` — and the device seen, its battery from the reported
 * voltage — each button press or motion a row in `node_events`. The UI's
 * devices page's inspector follows them (cache keys `device-readings`,
 * `device-events`). `link` is what the gateway told of a message's way
 * (hops, delay): the device keeps its last message's.
 */
@Injectable()
export class NodeDataService {
  private readonly log = new Logger('NodeData');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(UpdateQueueService) private readonly updateQueue: UpdateQueueService,
  ) {}

  async onSensor(
    deviceId: string,
    gatewayId: string,
    r: DecodedSensorReport,
    link?: GatewayLinkContext,
  ): Promise<void> {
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
        ...lastMessageWay(link),
        ...(r.batteryMv != null ? { battery: batteryPercentFromMv(r.batteryMv) } : {}),
        updatedAt: now,
      })
      .where(eq(devices.id, deviceId))
      .returning();
    if (updated) this.realtime.publishDeviceUpdate(toDevice(updated));
    this.realtime.publishCacheInvalidate(['device-readings', deviceId]);
  }

  /**
   * An event. One from the node's outbox (rule Q1) is taken
   * once — the node repeats it until our OnrpEventAck with its numbers
   * reached it — and confirmed every time, a repeat too (the confirmation
   * before got lost). Its time: the frame's, less the age the node gave.
   * Without one (the node restarted between the event and sending it,
   * and no longer knows) the frame's time stands in — when it arrived —
   * and the row says that the event's own time is not known (eventTime).
   */
  async onEvent(
    deviceId: string,
    gateway: { id: string; code: string },
    eui64Hex: string,
    e: DecodedNodeEvent,
  ): Promise<void> {
    const { ts, timeKnown } = eventTime(e);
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
        timeKnown,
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

  /**
   * A node's info: its hardware model and what it runs,
   * after each start and each join. Model 0 (none built in) keeps the
   * registry's.
   */
  async onInfo(
    deviceId: string,
    gatewayId: string,
    info: NodeInfoUplink,
    link?: GatewayLinkContext,
  ): Promise<void> {
    const now = new Date();
    const [updated] = await this.db
      .update(devices)
      .set({
        ...(info.hwModel !== 0 ? { hwModel: info.hwModel } : {}),
        firmware: info.firmware,
        firmwareBuild: info.build ?? null,
        lastSeenAt: now,
        servedByGatewayId: gatewayId,
        ...lastMessageWay(link),
        updatedAt: now,
      })
      .where(eq(devices.id, deviceId))
      .returning();
    if (!updated) return;
    const build = info.build ? ` (${info.build})` : '';
    this.log.log(`device ${deviceId}: model ${info.hwModel}, firmware ${info.firmware}${build}`);
    this.realtime.publishDeviceUpdate(toDevice(updated));
    // It may be the last node an update's next file waited for.
    await this.updateQueue.check();
  }

  /** A node's status report (battery, signal, firmware, its link): the device row and its telemetry. */
  async onStatus(
    deviceId: string,
    gatewayId: string,
    status: DeviceStatusUplink,
    link: GatewayLinkContext = {},
  ): Promise<void> {
    const v = { data: status };
    const [updated] = await this.db
      .update(devices)
      .set({
        battery: v.data.battery,
        signal: v.data.signal,
        firmware: v.data.firmware,
        // lastSeenAt = cloud time (presence); reportedAt = the node's `ts`.
        lastSeenAt: new Date(),
        reportedAt: v.data.ts,
        ...lastMessageWay(link),
        txPowerToParentDbm: v.data.txPowerToParentDbm,
        parentPathLossDb: v.data.parentPathLossDb,
        ackBroadcastTxPowerDbm: v.data.ackBroadcastTxPowerDbm,
        updatedAt: new Date(),
      })
      .where(eq(devices.id, deviceId))
      .returning();
    if (updated) this.realtime.publishDeviceUpdate(toDevice(updated));
    // A status report that names the version: as after a node info.
    if (updated && v.data.firmware !== undefined) await this.updateQueue.check();

    const mesh = meshFromContext(link);
    await this.db
      .insert(deviceTelemetry)
      .values({
        deviceId,
        gatewayId,
        battery: v.data.battery,
        signal: v.data.signal,
        // Not reported: the device's last known firmware (the update above
        // leaves an undefined field as it is).
        firmware: v.data.firmware ?? updated?.firmware ?? null,
        meshDepth: v.data.meshDepth ?? null,
        txPowerToParentDbm: v.data.txPowerToParentDbm,
        parentPathLossDb: v.data.parentPathLossDb,
        ackBroadcastTxPowerDbm: v.data.ackBroadcastTxPowerDbm,
        ...mesh,
        ts: v.data.ts,
      })
      .catch((err) => this.log.warn(`telemetry insert failed: ${(err as Error).message}`));
  }
}

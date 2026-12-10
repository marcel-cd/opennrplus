// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import { and, eq, isNull, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { toDevice } from '../devices/device-view.js';
import { registryDeviceCode } from '../nodes/registry-code.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { DropLog } from './drop-log.js';
import { MqttPublisherService } from './mqtt-publisher.service.js';

/** The network's largest message (plan 4.8). */
const APP_MESSAGE_MAX = 1500;

/**
 * A node app's own messages (doc/cloud/app-messages.org), passed on as
 * they are between the gateways and the app's backend, which is on the
 * broker's app listener: `app/<eui64>/up` from a node, `app/<eui64>/down`
 * to it. The cloud keeps none of them. A node's message keeps its last
 * seen time and the gateway it came through: a message to the node goes
 * through that one (before its first, the gateway that admitted it).
 */
@Injectable()
export class AppMessagesService {
  private readonly log = new Logger('AppMessages');
  private readonly dropped = new DropLog(60_000);

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  /** A joined node's message, from the gateway `gatewayId`. */
  async up(deviceId: string, gatewayId: string, eui64Hex: string, message: Uint8Array) {
    this.publisher.publishAppUp(eui64Hex, message);
    const now = new Date();
    const [row] = await this.db
      .update(devices)
      .set({ lastSeenAt: now, servedByGatewayId: gatewayId, updatedAt: now })
      .where(eq(devices.id, deviceId))
      .returning();
    if (row) this.realtime.publishDeviceUpdate(toDevice(row));
  }

  /**
   * The backend's message for a node. The MQTT QoS it was published with
   * is the mesh's (rule Q1): 0 best effort, 1 or 2 confirmed by the node.
   */
  async down(eui64Hex: string, message: Buffer, mqttQos: number): Promise<void> {
    if (message.length === 0 || message.length > APP_MESSAGE_MAX) {
      this.note(eui64Hex, `${message.length} octets: 1 to ${APP_MESSAGE_MAX} go`);
      return;
    }
    const [row] = await this.db
      .select({ gatewayCode: gateways.code })
      .from(nodeRegistry)
      .innerJoin(devices, and(eq(devices.code, registryDeviceCode), isNull(devices.releasedAt)))
      .innerJoin(
        gateways,
        eq(
          gateways.id,
          sql`coalesce(${devices.servedByGatewayId}, ${nodeRegistry.admittedByGatewayId})`,
        ),
      )
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64Hex, 'hex')))
      .limit(1);
    if (!row) {
      this.note(eui64Hex, 'no joined node with a gateway');
      return;
    }
    const qos = mqttQos > 0 ? 1 : 0;
    this.publisher.publishAppCommand(row.gatewayCode, eui64Hex, new Uint8Array(message), qos);
    this.log.debug(
      `app/${eui64Hex}/down: ${message.length} octets via ${row.gatewayCode}, QoS ${qos}`,
    );
  }

  private note(eui64Hex: string, why: string): void {
    if (this.dropped.shouldLog(eui64Hex)) {
      this.log.log(`drop app/${eui64Hex}/down: ${why} (next note for it in 60 s)`);
    }
  }
}

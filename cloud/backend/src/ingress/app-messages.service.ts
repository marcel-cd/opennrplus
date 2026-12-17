// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { GatewayLinkContext } from '@opennrplus/shared/mqtt/encoding';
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
import { lastMessageWay } from './uplink-raw.js';

/** The network's largest message. */
const APP_MESSAGE_MAX = 1500;

/**
 * A node app's own messages (doc/cloud/app-messages.org), passed on as
 * they are between the gateways and the app's backend, which is on the
 * broker's app listener: `app/<eui64>/up` from a node, `app/<eui64>/down`
 * to it. The cloud keeps none of them. A node's message keeps its last
 * seen time and the gateway it came through: a message to the node goes
 * through that one (before its first, the gateway that admitted it). What
 * became of a confirmed message to a node comes on `app/<eui64>/sent`
 * (CommandResultService).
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

  /**
   * A joined node's message, from the gateway `gatewayId`; `link`: what
   * that gateway told of its way (hops, delay), passed on beside it.
   */
  async up(
    deviceId: string,
    gatewayId: string,
    eui64Hex: string,
    message: Uint8Array,
    link: GatewayLinkContext = {},
  ) {
    this.publisher.publishAppUp(eui64Hex, message, link);
    const now = new Date();
    const [row] = await this.db
      .update(devices)
      .set({
        lastSeenAt: now,
        servedByGatewayId: gatewayId,
        ...lastMessageWay(link),
        updatedAt: now,
      })
      .where(eq(devices.id, deviceId))
      .returning();
    if (row) this.realtime.publishDeviceUpdate(toDevice(row));
  }

  /**
   * The backend's message for a node. The MQTT QoS it was published with
   * is the mesh's (rule Q1): 0 best effort, 1 or 2 confirmed by the node —
   * then the backend is told what became of it, with the MQTT 5 correlation
   * data it gave the message (`correlationData`), if any.
   */
  async down(
    eui64Hex: string,
    message: Buffer,
    mqttQos: number,
    correlationData?: Buffer,
  ): Promise<void> {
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
    this.publisher.publishAppCommand(
      row.gatewayCode,
      eui64Hex,
      new Uint8Array(message),
      qos,
      correlationData,
    );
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

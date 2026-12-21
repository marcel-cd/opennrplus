// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  ConflictException,
  Inject,
  Injectable,
  Logger,
  ServiceUnavailableException,
} from '@nestjs/common';
import { espChipName, type GatewayUpdate } from '@opennrplus/shared';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type GatewayRow, gateways } from '../db/schema/gateways.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { GatewayImagesService } from './gateway-images.service.js';
import {
  cloudUpdate,
  updateFromProgress,
  updateRefusal,
  withTrialRadio,
} from './gateway-update.rules.js';

/**
 * The gateway's own update (rule U1, doc/gateway/update.org): the
 * operator sends one gateway an image, the gateway tells how it goes
 * (TYPE_OTA_PROGRESS). Each word is a `gateway_update` audit row, and
 * the last one is the gateway's `update` in its row, so the gateway view
 * and its realtime push carry it.
 */
@Injectable()
export class GatewayUpdateService {
  private readonly log = new Logger('GatewayUpdate');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(GatewayImagesService) private readonly images: GatewayImagesService,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  /**
   * Sends the image on `tb/<code>/gw/image`. Refused (409) when the image
   * is for another host chip than the gateway's model has, the gateway is
   * offline or its last update is under way (gateway-update.rules.ts);
   * 503 while the cloud has no broker session.
   * The broker's refusal comes later, as `not_sent`.
   */
  async start(gatewayId: string, imageId: string, actorUserId: string): Promise<GatewayRow> {
    const g = await this.gateways.get(gatewayId);
    const image = await this.images.get(imageId);
    const why = updateRefusal(g, espChipName(image.chipId), new Date());
    if (why) throw new ConflictException(why);
    if (!this.publisher.connected) {
      throw new ServiceUnavailableException(
        'the cloud is not connected to its MQTT broker: try again in a moment',
      );
    }
    const { version } = image;
    const row = await this.record(g.id, cloudUpdate('sent', version, new Date()), {
      imageId: image.id,
      size: image.size,
      actorUserId,
    });
    const file = Buffer.isBuffer(image.data) ? image.data : Buffer.from(image.data);
    this.log.log(`gateway image ${version} to ${g.code}, ${file.length} octets`);
    this.publisher.publishGatewayImage(g.code, file).catch(async (err: Error) => {
      this.log.warn(`gateway image ${version} to ${g.code} not sent: ${err.message}`);
      await this.record(g.id, cloudUpdate('not_sent', version, new Date(), err.message));
    });
    return row ?? g;
  }

  /**
   * A gateway's TYPE_OTA_PROGRESS: audited as `gateway_update` with its
   * JSON and the gateway's time; a state the cloud knows becomes its
   * `update`, stamped with the cloud's time (a gateway's clock may be off).
   */
  async onProgress(gatewayId: string, ts: Date, payload: Record<string, unknown>): Promise<void> {
    await this.audit.record({
      gatewayId,
      event: 'gateway_update',
      detail: { ts: ts.toISOString(), ...payload },
    });
    const u = updateFromProgress(payload, new Date());
    if (!u) return;
    const g = await this.gateways.get(gatewayId);
    await this.setUpdate(gatewayId, withTrialRadio(u, (g.update as GatewayUpdate | null) ?? null));
  }

  private async record(
    gatewayId: string,
    u: GatewayUpdate,
    extra: Record<string, unknown> = {},
  ): Promise<GatewayRow | null> {
    await this.audit.record({
      gatewayId,
      event: 'gateway_update',
      detail: {
        state: u.state,
        version: u.version,
        ...(u.reason ? { reason: u.reason } : {}),
        ...extra,
      },
    });
    return this.setUpdate(gatewayId, u);
  }

  private async setUpdate(gatewayId: string, u: GatewayUpdate): Promise<GatewayRow | null> {
    const [row] = await this.db
      .update(gateways)
      .set({ update: u, updatedAt: new Date() })
      .where(eq(gateways.id, gatewayId))
      .returning();
    if (row) this.gateways.announce(row);
    return row ?? null;
  }
}

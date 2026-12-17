// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { GatewayImagesController } from './gateway-images.controller.js';
import { GatewayImagesService } from './gateway-images.service.js';
import { GatewayUpdateController } from './gateway-update.controller.js';
import { GatewayUpdateService } from './gateway-update.service.js';

/**
 * The gateway's own update (rule U1, doc/gateway/update.org): the images
 * the operator uploads, sending one to a gateway, what the gateway says.
 */
@Module({
  imports: [DbModule, GatewaysModule, MqttPublisherModule],
  controllers: [GatewayImagesController, GatewayUpdateController],
  providers: [GatewayImagesService, GatewayUpdateService],
  // For the ingress: the gateway's TYPE_OTA_PROGRESS events.
  exports: [GatewayUpdateService],
})
export class GatewayUpdateModule {}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { FirmwareController } from './firmware.controller.js';
import { FirmwareService } from './firmware.service.js';
import { NodeUpdateService } from './node-update.service.js';
import { UpdateController } from './update.controller.js';
import { UpdateService } from './update.service.js';

/**
 * Node firmware updates over the mesh (plan 7.1, doc/node/update.org): the
 * update files and the network's update control.
 */
@Module({
  imports: [DbModule, GatewaysModule, MqttPublisherModule],
  controllers: [FirmwareController, UpdateController],
  providers: [FirmwareService, UpdateService, NodeUpdateService],
  // NodeUpdateService: the nodes' update reports from the ingress.
  exports: [FirmwareService, NodeUpdateService],
})
export class FirmwareModule {}

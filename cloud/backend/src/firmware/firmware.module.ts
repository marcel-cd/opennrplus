// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
import { UpdateControlService } from './update-control.service.js';
import { UpdateQueueService } from './update-queue.service.js';

/**
 * Node firmware updates over the mesh (doc/node/update.org): the
 * update files and the network's update control.
 */
@Module({
  imports: [DbModule, GatewaysModule, MqttPublisherModule],
  controllers: [FirmwareController, UpdateController],
  providers: [
    FirmwareService,
    UpdateControlService,
    UpdateQueueService,
    UpdateService,
    NodeUpdateService,
  ],
  // For the ingress: the nodes' update reports (NodeUpdateService) and a
  // node's new version (UpdateQueueService).
  exports: [FirmwareService, NodeUpdateService, UpdateQueueService],
})
export class FirmwareModule {}

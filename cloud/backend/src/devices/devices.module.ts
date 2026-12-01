// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttIngressModule } from '../ingress/mqtt-ingress.module.js';
import { NodesModule } from '../nodes/nodes.module.js';
import { DevicesController } from './devices.controller.js';
import { DevicesService } from './devices.service.js';

@Module({
  // None of these import DevicesModule, so no cycle.
  imports: [GatewaysModule, MqttIngressModule, NodesModule],
  controllers: [DevicesController],
  providers: [DevicesService],
})
export class DevicesModule {}

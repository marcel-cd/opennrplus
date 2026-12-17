// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttIngressModule } from '../ingress/mqtt-ingress.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { NetworkModule } from '../network/network.module.js';
import { NodesModule } from '../nodes/nodes.module.js';
import { DeviceDataController } from './device-data.controller.js';
import { DeviceDataService } from './device-data.service.js';
import { DevicesController } from './devices.controller.js';
import { DevicesService } from './devices.service.js';
import { ReadingsController } from './readings.controller.js';

@Module({
  // None of these import DevicesModule, so no cycle.
  // NetworkModule: new keys when a node only a follower held is released (K2).
  imports: [GatewaysModule, MqttIngressModule, MqttPublisherModule, NetworkModule, NodesModule],
  controllers: [DevicesController, DeviceDataController, ReadingsController],
  providers: [DevicesService, DeviceDataService],
})
export class DevicesModule {}

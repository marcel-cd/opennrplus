// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttIngressModule } from '../ingress/mqtt-ingress.module.js';
import { NetworkController } from './network.controller.js';
import { NetworkConfigService } from './network-config.service.js';

@Module({
  imports: [DbModule, GatewaysModule, MqttIngressModule],
  controllers: [NetworkController],
  providers: [NetworkConfigService],
  exports: [NetworkConfigService],
})
export class NetworkModule {}

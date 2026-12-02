// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { NetworkController } from './network.controller.js';
import { NetworkConfigService } from './network-config.service.js';
import { NetworkOperatorController } from './network-operator.controller.js';
import { RekeyService } from './rekey.service.js';

@Module({
  // Not the ingress: the nodes and devices modules import this one (the rekey).
  imports: [DbModule, GatewaysModule, MqttPublisherModule],
  controllers: [NetworkController, NetworkOperatorController],
  providers: [NetworkConfigService, RekeyService],
  exports: [NetworkConfigService, RekeyService],
})
export class NetworkModule {}

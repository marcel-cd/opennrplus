// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { NetworkController } from './network.controller.js';
import { NetworkConfigService } from './network-config.service.js';
import { NetworkOperatorController } from './network-operator.controller.js';
import { NetworkStateService } from './network-state.service.js';
import { NodeRemovedService } from './node-removed.service.js';

@Module({
  // Not the ingress: the ingress imports this one (the owner's NetworkState).
  imports: [DbModule, GatewaysModule, MqttPublisherModule],
  controllers: [NetworkController, NetworkOperatorController],
  providers: [NetworkConfigService, NetworkStateService, NodeRemovedService],
  exports: [NetworkConfigService, NetworkStateService, NodeRemovedService],
})
export class NetworkModule {}

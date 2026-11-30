// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { forwardRef, Module } from '@nestjs/common';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { JrcModule } from '../jrc/jrc.module.js';
import { GatewayCheckService } from './gateway-check.service.js';
import { MqttIngressService } from './mqtt-ingress.service.js';
import { MqttPublisherService } from './mqtt-publisher.service.js';

@Module({
  // JrcModule depends back on MqttPublisherService: forward-ref the cycle.
  imports: [GatewaysModule, forwardRef(() => JrcModule)],
  providers: [MqttIngressService, MqttPublisherService, GatewayCheckService],
  // MqttIngressService: a device release drops the node from its cache.
  exports: [MqttPublisherService, MqttIngressService],
})
export class MqttIngressModule {}

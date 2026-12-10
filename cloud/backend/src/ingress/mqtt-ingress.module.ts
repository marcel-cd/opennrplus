// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DiagnosticsModule } from '../diagnostics/diagnostics.module.js';
import { FirmwareModule } from '../firmware/firmware.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { NodesModule } from '../nodes/nodes.module.js';
import { AppMessagesService } from './app-messages.service.js';
import { GatewayCheckService } from './gateway-check.service.js';
import { MqttIngressService } from './mqtt-ingress.service.js';
import { MqttPublisherModule } from './mqtt-publisher.module.js';
import { NodeDataService } from './node-data.service.js';

@Module({
  // NodesModule: the gateways' join reports (JoinReportService).
  imports: [GatewaysModule, MqttPublisherModule, NodesModule, DiagnosticsModule, FirmwareModule],
  providers: [MqttIngressService, GatewayCheckService, NodeDataService, AppMessagesService],
  // MqttIngressService: a device release drops the node from its cache.
  exports: [MqttPublisherModule, MqttIngressService],
})
export class MqttIngressModule {}

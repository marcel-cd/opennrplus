// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DiagnosticsModule } from '../diagnostics/diagnostics.module.js';
import { FirmwareModule } from '../firmware/firmware.module.js';
import { GatewayUpdateModule } from '../gateway-update/gateway-update.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { NetworkModule } from '../network/network.module.js';
import { NodesModule } from '../nodes/nodes.module.js';
import { PeerRelayService } from '../peer/peer-relay.service.js';
import { AppMessagesService } from './app-messages.service.js';
import { CommandResultService } from './command-result.service.js';
import { GatewayCheckService } from './gateway-check.service.js';
import { MqttIngressService } from './mqtt-ingress.service.js';
import { MqttPublisherModule } from './mqtt-publisher.module.js';
import { NodeDataService } from './node-data.service.js';

@Module({
  // NodesModule: the gateways' join reports (JoinReportService); NetworkModule:
  // the owner's NetworkState.
  imports: [
    GatewaysModule,
    MqttPublisherModule,
    NodesModule,
    NetworkModule,
    DiagnosticsModule,
    FirmwareModule,
    GatewayUpdateModule,
  ],
  providers: [
    MqttIngressService,
    GatewayCheckService,
    NodeDataService,
    AppMessagesService,
    CommandResultService,
    PeerRelayService,
  ],
  // MqttIngressService: a device release drops the node from its cache.
  exports: [MqttPublisherModule, MqttIngressService],
})
export class MqttIngressModule {}

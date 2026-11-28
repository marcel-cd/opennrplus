// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { forwardRef, Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttIngressModule } from '../ingress/mqtt-ingress.module.js';
import { JrcController } from './jrc.controller.js';
import { JrcService } from './jrc.service.js';
import { DbNodeMgmtStore, JrcMgmtService, NODE_MGMT_STORE } from './jrc-mgmt.service.js';
import { JrcPublisherService } from './jrc-publisher.service.js';

@Module({
  imports: [
    DbModule,
    // MqttPublisherService lives in the ingress module, which in turn
    // dispatches cojp frames into JrcService: forward-ref the cycle.
    forwardRef(() => MqttIngressModule),
    // GatewayAuditService (mgmt commands are audited), NetworkService.
    GatewaysModule,
  ],
  controllers: [JrcController],
  providers: [
    JrcService,
    JrcPublisherService,
    JrcMgmtService,
    DbNodeMgmtStore,
    { provide: NODE_MGMT_STORE, useExisting: DbNodeMgmtStore },
  ],
  exports: [JrcService, JrcPublisherService, JrcMgmtService],
})
export class JrcModule {}

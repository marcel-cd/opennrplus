// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { NetworkModule } from '../network/network.module.js';
import { ApprovalsController } from './approvals.controller.js';
import { ApprovalsService } from './approvals.service.js';
import { JoinLogController } from './join-log.controller.js';
import { JoinRecordService } from './join-record.service.js';
import { JoinReportService } from './join-report.service.js';
import { JoiningController } from './joining.controller.js';
import { JoiningService } from './joining.service.js';
import { RosterService } from './roster.service.js';

/**
 * The cloud's node registry as policy and record (plan 3.4,
 * doc/architecture.org J3): the operator's approvals, joining opened at
 * the gateways (3.4d2), the roster to the gateways, the gateways' join
 * reports and join logs, each member's join record for the gateway that
 * serves it next (2.9). The join runs at the gateways' join servers.
 */
@Module({
  // NetworkModule: the rekey when a joined node is blocked (plan 5.5).
  imports: [DbModule, GatewaysModule, MqttPublisherModule, NetworkModule],
  controllers: [ApprovalsController, JoinLogController, JoiningController],
  providers: [
    ApprovalsService,
    RosterService,
    JoinRecordService,
    JoinReportService,
    JoiningService,
  ],
  exports: [RosterService, JoinReportService],
})
export class NodesModule {}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { DiagnosticsController } from './diagnostics.controller.js';
import { DiagnosticsService } from './diagnostics.service.js';
import { DiagnosticsStoreService } from './diagnostics-store.service.js';

/** Diagnostics on command (plan 6.2); the ingress stores and reports to it. */
@Module({
  imports: [DbModule, GatewaysModule, MqttPublisherModule],
  controllers: [DiagnosticsController],
  providers: [DiagnosticsService, DiagnosticsStoreService],
  exports: [DiagnosticsService, DiagnosticsStoreService],
})
export class DiagnosticsModule {}

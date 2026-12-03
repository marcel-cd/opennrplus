// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { RealtimeModule } from '../realtime/realtime.module.js';
import { DiagTell } from './diag-tell.js';
import { DiagnosticsController } from './diagnostics.controller.js';
import { DiagnosticsService } from './diagnostics.service.js';

/** Diagnostics On / Off, live only (plan 6.3b); the ingress reports to it. */
@Module({
  imports: [DbModule, GatewaysModule, MqttPublisherModule, RealtimeModule],
  controllers: [DiagnosticsController],
  providers: [DiagnosticsService, DiagTell],
  exports: [DiagnosticsService],
})
export class DiagnosticsModule {}

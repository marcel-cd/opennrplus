// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { GatewayRegistryModule } from '../gateway-registry/gateway-registry.module.js';
import { AirtimeService } from './airtime.service.js';
import { GatewayAuditService } from './audit.service.js';
import { GatewaysController } from './gateways.controller.js';
import { GatewaysService } from './gateways.service.js';
import { NetworkService } from './network.service.js';
import { PkiService } from './pki.service.js';
import { SettingsService } from './settings.service.js';

@Module({
  imports: [DbModule, GatewayRegistryModule],
  controllers: [GatewaysController],
  providers: [
    GatewaysService,
    PkiService,
    GatewayAuditService,
    NetworkService,
    AirtimeService,
    SettingsService,
  ],
  // The ingress uses the fingerprint lookup + audit and stores the airtime
  // policies; the JRC the network keys.
  exports: [GatewaysService, GatewayAuditService, NetworkService, AirtimeService, SettingsService],
})
export class GatewaysModule {}

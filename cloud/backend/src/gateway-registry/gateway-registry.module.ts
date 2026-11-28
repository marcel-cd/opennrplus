// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { PlatformAdminGuard } from '../common/platform-admin.guard.js';
import { DbModule } from '../db/db.module.js';
import { ClaimService } from '../gateways/claim.service.js';
import { GatewayRegistryController } from './gateway-registry.controller.js';
import { GatewayRegistryService } from './gateway-registry.service.js';

@Module({
  imports: [DbModule],
  controllers: [GatewayRegistryController],
  // ClaimService here too: GatewaysModule depends on us, not the reverse.
  providers: [GatewayRegistryService, ClaimService, PlatformAdminGuard],
  exports: [GatewayRegistryService],
})
export class GatewayRegistryModule {}

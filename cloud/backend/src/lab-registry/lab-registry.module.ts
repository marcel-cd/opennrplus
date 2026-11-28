// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { PlatformAdminGuard } from '../common/platform-admin.guard.js';
import { DbModule } from '../db/db.module.js';
import { LabRegistryController } from './lab-registry.controller.js';
import { LabRegistryService } from './lab-registry.service.js';

// Lab tooling registers flashed nodes so the JRC has their PSK when they join.
@Module({
  imports: [DbModule],
  controllers: [LabRegistryController],
  providers: [LabRegistryService, PlatformAdminGuard],
  exports: [LabRegistryService],
})
export class LabRegistryModule {}

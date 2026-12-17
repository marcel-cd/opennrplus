// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { PlatformAdminGuard } from '../common/platform-admin.guard.js';
import { DbModule } from '../db/db.module.js';
import { GatewaysModule } from '../gateways/gateways.module.js';
import { NodesModule } from '../nodes/nodes.module.js';
import { LabRegistryController } from './lab-registry.controller.js';
import { LabRegistryService } from './lab-registry.service.js';
import { RegisteredNodesController } from './registered-nodes.controller.js';

// Lab tooling registers flashed nodes so the JRC has their PSK when they join;
// the operator UI lists them (RegisteredNodesController).
@Module({
  imports: [DbModule, GatewaysModule, NodesModule],
  controllers: [LabRegistryController, RegisteredNodesController],
  providers: [LabRegistryService, PlatformAdminGuard],
  exports: [LabRegistryService],
})
export class LabRegistryModule {}

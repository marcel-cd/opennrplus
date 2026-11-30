// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Body, Controller, Get, Inject, Post, UseGuards } from '@nestjs/common';
import { RegisterNodeInput } from '@opennrplus/shared';
import { PlatformAdminGuard } from '../common/platform-admin.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { LabRegistryService } from './lab-registry.service.js';

/**
 * Lab-line registry for nodes, next to the gateway registry and behind the
 * same PLATFORM_ADMIN_TOKEN bearer. The lab tool calls it once per node
 * after burning the PSK_JRC (task 5.1).
 */
@Controller('admin/registry/nodes')
@UseGuards(PlatformAdminGuard)
export class LabRegistryController {
  constructor(@Inject(LabRegistryService) private readonly svc: LabRegistryService) {}

  @Get()
  list() {
    return this.svc.list();
  }

  @Post()
  register(@Body(new ZodValidationPipe(RegisterNodeInput)) input: RegisterNodeInput) {
    return this.svc.register(input);
  }
}

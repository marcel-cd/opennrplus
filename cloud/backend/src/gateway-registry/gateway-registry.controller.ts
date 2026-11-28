// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { DisableGatewayInput, RegisterGatewayInput } from '@opennrplus/shared';
import { Body, Controller, Get, HttpCode, Inject, Param, Post, UseGuards } from '@nestjs/common';
import { PlatformAdminGuard } from '../common/platform-admin.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { GatewayRegistryService } from './gateway-registry.service.js';

/** Registry surface for factory-cli, guarded by the PLATFORM_ADMIN_TOKEN bearer. */
@Controller('admin/registry')
@UseGuards(PlatformAdminGuard)
export class GatewayRegistryController {
  constructor(@Inject(GatewayRegistryService) private readonly svc: GatewayRegistryService) {}

  @Get()
  list() {
    return this.svc.list();
  }

  @Post()
  register(@Body(new ZodValidationPipe(RegisterGatewayInput)) input: RegisterGatewayInput) {
    return this.svc.register(input);
  }

  @Post(':serial/disable')
  @HttpCode(200)
  disable(
    @Param('serial') serial: string,
    @Body(new ZodValidationPipe(DisableGatewayInput)) input: DisableGatewayInput,
  ) {
    return this.svc.disable(serial, input.reason);
  }

  @Post(':serial/enable')
  @HttpCode(200)
  enable(@Param('serial') serial: string) {
    return this.svc.enable(serial);
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Body, Controller, Get, HttpCode, Inject, Post, UseGuards } from '@nestjs/common';
import { InstallUpdateInput, StartUpdateInput, type UpdateStatus } from '@opennrplus/shared';
import { OperatorGuard } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { UpdateService } from './update.service.js';

/** The node update in the network (plan 7.1c): start, install, stop, where it stands. */
@Controller('updates')
@UseGuards(OperatorGuard)
export class UpdateController {
  constructor(@Inject(UpdateService) private readonly updates: UpdateService) {}

  @Get('status')
  status(): Promise<UpdateStatus> {
    return this.updates.status();
  }

  @Post('start')
  @HttpCode(200)
  start(
    @Body(new ZodValidationPipe(StartUpdateInput)) body: StartUpdateInput,
  ): Promise<UpdateStatus> {
    return this.updates.start(body.firmwareId);
  }

  @Post('install')
  @HttpCode(200)
  install(
    @Body(new ZodValidationPipe(InstallUpdateInput)) body: InstallUpdateInput,
  ): Promise<UpdateStatus> {
    return this.updates.install(body.evenIfMissing);
  }

  @Post('stop')
  @HttpCode(200)
  stop(): Promise<UpdateStatus> {
    return this.updates.stop();
  }
}

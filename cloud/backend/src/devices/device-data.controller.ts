// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  Body,
  Controller,
  Get,
  HttpCode,
  Inject,
  Param,
  ParseUUIDPipe,
  Post,
  Query,
  UseGuards,
} from '@nestjs/common';
import { LedSetInput } from '@opennrplus/shared';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { DeviceDataService } from './device-data.service.js';

/** A device's sensor readings, events and LED (plan 01 3.3, 5.3). */
@UseGuards(OperatorGuard)
@Controller('devices/:id')
export class DeviceDataController {
  constructor(@Inject(DeviceDataService) private readonly data: DeviceDataService) {}

  /** The last `hours` (1..168, default 24), oldest first. */
  @Get('readings')
  readings(@Param('id', new ParseUUIDPipe()) id: string, @Query('hours') hours?: string) {
    const h = Math.min(168, Math.max(1, Number.parseInt(hours ?? '24', 10) || 24));
    return this.data.readings(id, h);
  }

  /** The newest first. */
  @Get('events')
  events(@Param('id', new ParseUUIDPipe()) id: string) {
    return this.data.events(id);
  }

  @Post('led')
  @HttpCode(202)
  async led(
    @OperatorId() userId: string,
    @Param('id', new ParseUUIDPipe()) id: string,
    @Body(new ZodValidationPipe(LedSetInput)) input: LedSetInput,
  ) {
    await this.data.setLed(id, input, userId);
    return { ok: true };
  }
}

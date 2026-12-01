// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  Body,
  Controller,
  HttpCode,
  Inject,
  Param,
  ParseUUIDPipe,
  Post,
  UseGuards,
} from '@nestjs/common';
import { OpenJoiningInput } from '@opennrplus/shared';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { JoiningService } from './joining.service.js';

/** Joining opened by the operator (plan 3.4d2): at a gateway, or everywhere. */
@Controller()
@UseGuards(OperatorGuard)
export class JoiningController {
  constructor(@Inject(JoiningService) private readonly joining: JoiningService) {}

  @Post('gateways/:id/joining')
  @HttpCode(202)
  async openAt(
    @OperatorId() userId: string,
    @Param('id', new ParseUUIDPipe()) id: string,
    @Body(new ZodValidationPipe(OpenJoiningInput)) input: OpenJoiningInput,
  ) {
    await this.joining.open(id, input.seconds, userId);
    return { ok: true };
  }

  @Post('gateways/:id/joining/close')
  @HttpCode(202)
  async closeAt(@OperatorId() userId: string, @Param('id', new ParseUUIDPipe()) id: string) {
    await this.joining.close(id, userId);
    return { ok: true };
  }

  @Post('joining')
  @HttpCode(202)
  async openAll(
    @OperatorId() userId: string,
    @Body(new ZodValidationPipe(OpenJoiningInput)) input: OpenJoiningInput,
  ) {
    await this.joining.open(null, input.seconds, userId);
    return { ok: true };
  }

  @Post('joining/close')
  @HttpCode(202)
  async closeAll(@OperatorId() userId: string) {
    await this.joining.close(null, userId);
    return { ok: true };
  }
}

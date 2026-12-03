// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { BadRequestException, Body, Controller, Get, Inject, Put, UseGuards } from '@nestjs/common';
import {
  DIAG_INTERVAL_KEY,
  DiagnosticsChange,
  type DiagnosticsState,
  settingProblem,
} from '@opennrplus/shared';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { SettingsService } from '../gateways/settings.service.js';
import { DiagnosticsService } from './diagnostics.service.js';

/**
 * Diagnostics for the operator (plan 6.3b): On / Off and the interval;
 * the state carries every reporter's latest round. Nothing is stored, so
 * there is no download.
 */
@Controller('diagnostics')
@UseGuards(OperatorGuard)
export class DiagnosticsController {
  constructor(
    @Inject(DiagnosticsService) private readonly diag: DiagnosticsService,
    @Inject(SettingsService) private readonly settings: SettingsService,
  ) {}

  @Get()
  state(): DiagnosticsState {
    return this.diag.state();
  }

  @Put()
  async change(
    @OperatorId() userId: string,
    @Body(new ZodValidationPipe(DiagnosticsChange)) body: DiagnosticsChange,
  ): Promise<DiagnosticsState> {
    if (body.intervalS != null) {
      // The gateways' safe range when they report one (plan 4.10b).
      const key = (await this.settings.view()).app.find((k) => k.name === DIAG_INTERVAL_KEY);
      const problem = key ? settingProblem(key, body.intervalS) : null;
      if (problem) throw new BadRequestException(problem);
    }
    await this.diag.change(body, userId);
    return this.diag.state();
  }
}

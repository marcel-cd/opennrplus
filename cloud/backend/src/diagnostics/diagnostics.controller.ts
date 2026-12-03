// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Readable } from 'node:stream';
import {
  BadRequestException,
  Body,
  Controller,
  Get,
  Inject,
  Post,
  Query,
  Res,
  UseGuards,
} from '@nestjs/common';
import { DiagnosticsStart, type DiagnosticsState } from '@opennrplus/shared';
import type { FastifyReply } from 'fastify';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { DiagnosticsService } from './diagnostics.service.js';
import { DiagnosticsStoreService } from './diagnostics-store.service.js';

/**
 * Diagnostics on command for the operator (plan 6.2): the window and what
 * came in, start / stop, and the sections of a time range as a JSON
 * download (an array, in the order they came).
 */
@Controller('diagnostics')
@UseGuards(OperatorGuard)
export class DiagnosticsController {
  constructor(
    @Inject(DiagnosticsService) private readonly diag: DiagnosticsService,
    @Inject(DiagnosticsStoreService) private readonly store: DiagnosticsStoreService,
  ) {}

  @Get()
  state(): Promise<DiagnosticsState> {
    return this.diag.state();
  }

  @Post()
  async start(
    @OperatorId() userId: string,
    @Body(new ZodValidationPipe(DiagnosticsStart)) body: DiagnosticsStart,
  ): Promise<DiagnosticsState> {
    await this.diag.start(body.seconds, body.intervalS, userId);
    return this.diag.state();
  }

  /** `from` / `to`: ISO times; default the last window, else the last 24 h. */
  @Get('export')
  async export(
    @Query('from') fromQ: string | undefined,
    @Query('to') toQ: string | undefined,
    @Res() reply: FastifyReply,
  ): Promise<void> {
    const st = await this.diag.state();
    const to = toQ ? new Date(toQ) : new Date();
    const from = fromQ
      ? new Date(fromQ)
      : (st.startedAt ?? new Date(to.getTime() - 24 * 3600 * 1000));
    if (Number.isNaN(from.getTime()) || Number.isNaN(to.getTime()) || from > to) {
      throw new BadRequestException('from / to: ISO times, from before to');
    }
    const store = this.store;
    async function* json() {
      let first = true;
      yield '[';
      for await (const page of store.rows(from, to)) {
        for (const r of page) {
          yield (first ? '\n' : ',\n') + JSON.stringify(r);
          first = false;
        }
      }
      yield '\n]\n';
    }
    const name = `diagnostics-${from.toISOString()}-${to.toISOString()}.json`.replace(/:/g, '');
    reply
      .header('content-type', 'application/json')
      .header('content-disposition', `attachment; filename="${name}"`)
      .send(Readable.from(json()));
  }
}

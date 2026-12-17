// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  Body,
  Controller,
  Delete,
  Get,
  Header,
  HttpCode,
  Inject,
  Param,
  ParseUUIDPipe,
  Patch,
  Post,
  Res,
  ServiceUnavailableException,
  UseGuards,
} from '@nestjs/common';
import { ReorderGatewaysInput, UpdateGatewayInput } from '@opennrplus/shared';
import type { FastifyReply } from 'fastify';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { GatewayAuditService } from './audit.service.js';
import { GatewaysService } from './gateways.service.js';
import { RevocationService } from './revocation.service.js';

@Controller('gateways')
export class GatewaysController {
  constructor(
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(RevocationService) private readonly revocations: RevocationService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  // Gateway-facing, no session. (A gateway's way in: adding.controller.ts.)

  /**
   * The certificate revocation list, PEM: the gateway certificates the
   * broker refuses. The dev broker reads it as a file (`MQTT_CRL_PATH`);
   * a broker that cannot fetches it here on a timer.
   */
  @Get('crl.pem')
  @Header('Content-Type', 'application/x-pem-file')
  async crl(@Res({ passthrough: true }) res: FastifyReply) {
    let pem: string;
    try {
      pem = await this.revocations.crlPem();
    } catch (err) {
      throw new ServiceUnavailableException(`no revocation list: ${(err as Error).message}`);
    }
    res.header('Cache-Control', 'public, max-age=60');
    return pem;
  }

  // === Operator endpoints ===

  @Get()
  @UseGuards(OperatorGuard)
  list() {
    return this.gateways.list();
  }

  // Above `:id` so the literal segment isn't parsed as a UUID.
  @Post('reorder')
  @UseGuards(OperatorGuard)
  @HttpCode(204)
  async reorder(@Body(new ZodValidationPipe(ReorderGatewaysInput)) input: ReorderGatewaysInput) {
    await this.gateways.reorder(input);
  }

  @Get(':id')
  @UseGuards(OperatorGuard)
  get(@Param('id', new ParseUUIDPipe()) id: string) {
    return this.gateways.get(id);
  }

  @Get(':id/audit')
  @UseGuards(OperatorGuard)
  async auditLog(@Param('id', new ParseUUIDPipe()) id: string) {
    await this.gateways.get(id);
    return this.audit.list(id);
  }

  @Patch(':id')
  @UseGuards(OperatorGuard)
  update(
    @Param('id', new ParseUUIDPipe()) id: string,
    @Body(new ZodValidationPipe(UpdateGatewayInput)) input: UpdateGatewayInput,
  ) {
    return this.gateways.update(id, input);
  }

  @Delete(':id')
  @UseGuards(OperatorGuard)
  @HttpCode(204)
  async remove(@OperatorId() userId: string, @Param('id', new ParseUUIDPipe()) id: string) {
    await this.gateways.remove(id, userId);
  }
}

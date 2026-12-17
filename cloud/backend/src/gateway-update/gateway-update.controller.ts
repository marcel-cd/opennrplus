// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
import { StartGatewayUpdateInput } from '@opennrplus/shared';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { GatewayUpdateService } from './gateway-update.service.js';

/**
 * Starting a gateway's own update (rule U1): `{ imageId }`; answers the
 * gateway with its `update` at `sent`. 409 with the reason when it is
 * offline or its last update is under way.
 */
@Controller('gateways')
@UseGuards(OperatorGuard)
export class GatewayUpdateController {
  constructor(@Inject(GatewayUpdateService) private readonly updates: GatewayUpdateService) {}

  @Post(':id/update')
  @HttpCode(200)
  start(
    @OperatorId() userId: string,
    @Param('id', ParseUUIDPipe) id: string,
    @Body(new ZodValidationPipe(StartGatewayUpdateInput)) input: StartGatewayUpdateInput,
  ) {
    return this.updates.start(id, input.imageId, userId);
  }
}

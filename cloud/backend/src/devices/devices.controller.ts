// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  Body,
  Controller,
  Delete,
  Get,
  HttpCode,
  Inject,
  Param,
  ParseUUIDPipe,
  Patch,
  UseGuards,
} from '@nestjs/common';
import { UpdateDeviceInput } from '@opennrplus/shared';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { DevicesService } from './devices.service.js';

// Devices appear on a JRC commit; there is no manual provisioning.
@UseGuards(OperatorGuard)
@Controller('devices')
export class DevicesController {
  constructor(@Inject(DevicesService) private readonly devices: DevicesService) {}

  @Get()
  list() {
    return this.devices.list();
  }

  @Get(':id')
  get(@Param('id', new ParseUUIDPipe()) id: string) {
    return this.devices.get(id);
  }

  @Patch(':id')
  update(
    @Param('id', new ParseUUIDPipe()) id: string,
    @Body(new ZodValidationPipe(UpdateDeviceInput)) input: UpdateDeviceInput,
  ) {
    return this.devices.update(id, input);
  }

  /** Release the node (it must rejoin and be approved again); audited with the operator. */
  @Delete(':id')
  @HttpCode(204)
  async remove(@OperatorId() userId: string, @Param('id', new ParseUUIDPipe()) id: string) {
    await this.devices.remove(id, userId);
  }
}

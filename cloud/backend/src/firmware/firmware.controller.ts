// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  Body,
  Controller,
  Delete,
  Get,
  HttpCode,
  Inject,
  Param,
  ParseUUIDPipe,
  Post,
  Query,
  UseGuards,
} from '@nestjs/common';
import type { FirmwareImage } from '@opennrplus/shared';
import { OperatorGuard } from '../common/operator.guard.js';
import { FirmwareService } from './firmware.service.js';

/**
 * Node update files (plan 7.1d): the file as the request body
 * (`application/octet-stream`, main.ts): the build's .ota file; an optional note
 * in the query.
 */
@Controller('firmware')
@UseGuards(OperatorGuard)
export class FirmwareController {
  constructor(@Inject(FirmwareService) private readonly firmware: FirmwareService) {}

  @Get()
  list(): Promise<FirmwareImage[]> {
    return this.firmware.list();
  }

  @Post()
  upload(@Body() body: unknown, @Query('note') note?: string): Promise<FirmwareImage> {
    if (!Buffer.isBuffer(body) || body.length === 0) {
      throw new BadRequestException('send the .ota file as application/octet-stream');
    }
    return this.firmware.upload(body, note?.trim().slice(0, 200) || null);
  }

  @Delete(':id')
  @HttpCode(204)
  remove(@Param('id', ParseUUIDPipe) id: string): Promise<void> {
    return this.firmware.remove(id);
  }
}

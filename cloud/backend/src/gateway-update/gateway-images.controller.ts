// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
  UseGuards,
} from '@nestjs/common';
import type { GatewayImage } from '@opennrplus/shared';
import { OperatorGuard } from '../common/operator.guard.js';
import { GatewayImagesService } from './gateway-images.service.js';

/**
 * Gateway images (rule U1): the file as the request body
 * (`application/octet-stream`, main.ts), `gateway-<version>.bin` of the
 * gateway's build.
 */
@Controller('gateway-images')
@UseGuards(OperatorGuard)
export class GatewayImagesController {
  constructor(@Inject(GatewayImagesService) private readonly images: GatewayImagesService) {}

  @Get()
  list(): Promise<GatewayImage[]> {
    return this.images.list();
  }

  @Post()
  upload(@Body() body: unknown): Promise<GatewayImage> {
    if (!Buffer.isBuffer(body) || body.length === 0) {
      throw new BadRequestException(
        'send gateway-<version>.bin as application/octet-stream (make gateway-image)',
      );
    }
    return this.images.upload(body);
  }

  @Delete(':id')
  @HttpCode(204)
  remove(@Param('id', ParseUUIDPipe) id: string): Promise<void> {
    return this.images.remove(id);
  }
}

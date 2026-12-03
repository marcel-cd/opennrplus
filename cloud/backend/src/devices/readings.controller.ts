// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Controller, Get, Inject, UseGuards } from '@nestjs/common';
import type { LatestReading } from '@opennrplus/shared';
import { OperatorGuard } from '../common/operator.guard.js';
import { DeviceDataService } from './device-data.service.js';

/** Every node's latest reading in one call, for the lists (plan 6.3c). */
@Controller('readings')
@UseGuards(OperatorGuard)
export class ReadingsController {
  constructor(@Inject(DeviceDataService) private readonly data: DeviceDataService) {}

  @Get('latest')
  latest(): Promise<LatestReading[]> {
    return this.data.latest();
  }
}

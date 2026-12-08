// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { FirmwareController } from './firmware.controller.js';
import { FirmwareService } from './firmware.service.js';

/** Node firmware for updates over the mesh (plan 7.1, doc/node/update.org). */
@Module({
  imports: [DbModule],
  controllers: [FirmwareController],
  providers: [FirmwareService],
  exports: [FirmwareService],
})
export class FirmwareModule {}

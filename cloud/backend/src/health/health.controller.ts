// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Controller, Get, Inject } from '@nestjs/common';
import { sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';

@Controller('health')
export class HealthController {
  constructor(@Inject(DB) private readonly db: Db) {}

  @Get()
  async check() {
    const started = performance.now();
    await this.db.execute(sql`select 1`);
    return {
      status: 'ok',
      uptimeSec: Math.round(process.uptime()),
      dbLatencyMs: Math.round(performance.now() - started),
      version: process.env.APP_VERSION ?? 'dev',
    };
  }
}

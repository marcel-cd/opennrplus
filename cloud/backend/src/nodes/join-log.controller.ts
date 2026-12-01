// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Controller, Get, Inject, UseGuards } from '@nestjs/common';
import type { JoinLogItem } from '@opennrplus/shared';
import { desc, eq } from 'drizzle-orm';
import { OperatorGuard } from '../common/operator.guard.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { joinLog } from '../db/schema/join-log.js';

/** Below this a gateway's `t` is its uptime, not unix time. */
const UNIX_FROM = 1_000_000_000;
const LIMIT = 200;

/** The gateways' join logs (J3), newest first (plan 3.4b). */
@Controller()
@UseGuards(OperatorGuard)
export class JoinLogController {
  constructor(@Inject(DB) private readonly db: Db) {}

  @Get('join-log')
  async list(): Promise<JoinLogItem[]> {
    const rows = await this.db
      .select({ e: joinLog, gateway: gateways.code })
      .from(joinLog)
      .leftJoin(gateways, eq(gateways.id, joinLog.gatewayId))
      .orderBy(desc(joinLog.receivedAt), desc(joinLog.seq))
      .limit(LIMIT);
    return rows.map(({ e, gateway }) => ({
      gatewayCode: gateway,
      seq: e.seq,
      t: e.t,
      at: e.t >= UNIX_FROM ? new Date(e.t * 1000) : null,
      event: e.event as JoinLogItem['event'],
      eui64: e.eui64 ? Buffer.from(e.eui64).toString('hex') : null,
      detail: e.detail,
      reason: e.reason,
      how: (e.how as JoinLogItem['how']) ?? null,
      receivedAt: e.receivedAt,
    }));
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, NotFoundException } from '@nestjs/common';
import { and, eq, isNotNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';

/** JoinCommand.open_s for "until closed". */
export const JOINING_UNTIL_CLOSED = 0xffffffff;

/**
 * The operator opens joining at a gateway or at every gateway, or closes
 * it (plan 3.4d2, doc/architecture.org J2 Remote): a JoinCommand on
 * `tb/<gw>/join/cmd`. While it is open the gateway answers an unknown node
 * "pending" and reports it (JoinReportService); approved, the roster lets
 * it in. The gateway's status says whether joining is open; the command is
 * not retained — a gateway offline misses it.
 */
@Injectable()
export class JoiningService {
  private readonly log = new Logger('Joining');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  /** `seconds` null: until closed. `gatewayId` null: every gateway. */
  async open(gatewayId: string | null, seconds: number | null, actorUserId: string) {
    const openS = seconds ?? JOINING_UNTIL_CLOSED;
    for (const g of await this.targets(gatewayId)) {
      this.publisher.publishJoinCommand(g.code, openS);
      await this.audit.record({
        gatewayId: g.id,
        event: 'joining_opened',
        detail: { seconds, actorUserId },
      });
      this.log.log(
        `joining open at ${g.code} ${seconds === null ? 'until closed' : `for ${seconds} s`}`,
      );
    }
  }

  async close(gatewayId: string | null, actorUserId: string) {
    for (const g of await this.targets(gatewayId)) {
      this.publisher.publishJoinCommand(g.code, 0);
      await this.audit.record({
        gatewayId: g.id,
        event: 'joining_closed',
        detail: { actorUserId },
      });
      this.log.log(`joining closed at ${g.code}`);
    }
  }

  private async targets(gatewayId: string | null) {
    const rows = await this.db
      .select({ id: gateways.id, code: gateways.code })
      .from(gateways)
      .where(
        gatewayId === null
          ? isNotNull(gateways.enrolledAt)
          : and(eq(gateways.id, gatewayId), isNotNull(gateways.enrolledAt)),
      );
    if (gatewayId !== null && rows.length === 0) {
      throw new NotFoundException('no enrolled gateway with this id');
    }
    return rows;
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { ParsedTopic } from '@opennrplus/shared';
import { eq } from 'drizzle-orm';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { GatewaysService } from '../gateways/gateways.service.js';

/** Which gateway an uplink comes from, and whether it may speak (ingress). */
@Injectable()
export class GatewayCheckService {
  private readonly log = new Logger('MqttIngress');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(GatewayAuditService) private readonly gatewayAudit: GatewayAuditService,
  ) {}

  /**
   * Who may mutate state. Two paths:
   *  - the broker forwards a cert fingerprint (EMQX): look up that exact
   *    gateway and check CN against the topic;
   *  - Mosquitto: on the mTLS listener `use_identity_as_username` + the
   *    `tb/%u/#` ACL already pin the cert CN to the topic, so the topic
   *    is trusted and only the row's status is checked.
   * Without MQTT_REQUIRE_MTLS any known gateway code passes (dev).
   * Returns the gateway id, or null when the frame is dropped.
   */
  async check(
    parsed: ParsedTopic,
    topic: string,
    certFingerprint: string | null,
  ): Promise<string | null> {
    if (env.MQTT_REQUIRE_MTLS && certFingerprint) {
      const gateway = await this.gateways.byFingerprint(certFingerprint);
      if (gateway?.status !== 'active') {
        await this.gatewayAudit.record({
          event: 'spoof_attempt',
          certFp: certFingerprint,
          detail: { reason: 'unknown-or-inactive-gateway', topic },
        });
        this.log.warn(`drop ${topic}: fingerprint not active`);
        return null;
      }
      if (gateway.serial !== parsed.gatewayCode) {
        await this.gatewayAudit.record({
          gatewayId: gateway.id,
          event: 'spoof_attempt',
          certFp: certFingerprint,
          detail: {
            reason: 'cn-topic-mismatch',
            expected: gateway.serial,
            got: parsed.gatewayCode,
          },
        });
        this.log.warn(
          `drop ${topic}: cert serial ${gateway.serial} != topic ${parsed.gatewayCode}`,
        );
        return null;
      }
      return gateway.id;
    }

    if (env.MQTT_REQUIRE_MTLS) {
      const [row] = await this.db
        .select({ id: gateways.id, status: gateways.status })
        .from(gateways)
        .where(eq(gateways.code, parsed.gatewayCode))
        .limit(1);
      if (row?.status !== 'active') {
        await this.gatewayAudit.record({
          gatewayId: row?.id ?? null,
          event: 'spoof_attempt',
          detail: { reason: 'unknown-or-inactive-gateway', topic },
        });
        this.log.warn(`drop ${topic}: gateway ${parsed.gatewayCode} not active`);
        return null;
      }
      return row.id;
    }

    const id = await this.resolveGatewayId(parsed.gatewayCode);
    if (!id) this.log.warn(`drop ${topic}: unknown gateway code ${parsed.gatewayCode}`);
    return id;
  }

  // Not cached: a released gateway must stop resolving at once.
  private async resolveGatewayId(gatewayCode: string): Promise<string | null> {
    const [row] = await this.db
      .select({ id: gateways.id })
      .from(gateways)
      .where(eq(gateways.code, gatewayCode))
      .limit(1);
    return row?.id ?? null;
  }
}

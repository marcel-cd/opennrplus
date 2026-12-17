// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Logger } from '@nestjs/common';
import { GatewayEventUplink } from '@opennrplus/shared';
import type { DecodedUplink } from '@opennrplus/shared/mqtt/encoding';
import type { GatewayUpdateService } from '../gateway-update/gateway-update.service.js';
import type { GatewayAuditService } from '../gateways/audit.service.js';
import { decodedToRaw } from './uplink-raw.js';

type GatewayEventFrame = Extract<DecodedUplink, { kind: 'gw/event' }>;

/**
 * A gateway's lifecycle frame (`tb/<gw>/gw/event`) into `gateway_audit`,
 * its JSON payload as the row's detail. The progress of its own update
 * (TYPE_OTA_PROGRESS, rule U1) goes to GatewayUpdateService: a
 * `gateway_update` row and the gateway's `update`.
 */
export class GatewayEvents {
  constructor(
    private readonly audit: GatewayAuditService,
    private readonly updates: GatewayUpdateService,
    private readonly log: Logger,
  ) {}

  async handle(gatewayId: string, decoded: GatewayEventFrame): Promise<void> {
    const v = GatewayEventUplink.safeParse(decodedToRaw(decoded));
    if (!v.success) {
      this.log.warn(`invalid gw/event payload: ${v.error.message}`);
      return;
    }
    if (v.data.type === 'ota_progress') {
      await this.updates.onProgress(gatewayId, v.data.ts, v.data.payload ?? {});
      return;
    }
    await this.audit.record({
      gatewayId,
      event: v.data.type,
      detail: { ts: v.data.ts.toISOString(), ...(v.data.payload ?? {}) },
    });
  }
}

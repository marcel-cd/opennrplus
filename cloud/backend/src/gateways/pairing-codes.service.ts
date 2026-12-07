// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { networkInterfaces } from 'node:os';
import { Inject, Injectable } from '@nestjs/common';
import type { AddGatewayInput, PairingCode } from '@opennrplus/shared';
import { and, eq, gt, isNull, lt } from 'drizzle-orm';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gatewayPairingCodes } from '../db/schema/gateway-adding.js';
import {
  hashPairingCode,
  isLocalUrl,
  newPairingCode,
  PAIRING_CODE_MINUTES,
  shortFingerprint,
} from './adding.rules.js';
import { GatewayAuditService } from './audit.service.js';
import { GatewaysService } from './gateways.service.js';

/**
 * Pairing codes (rule G1, plan 2.7): the way in for a gateway that is not
 * in the cloud's LAN. The operator gets a code that works once and for
 * 15 minutes and types it, with the cloud's address, at the gateway; the
 * gateway's hello with that code is added at once. Only the code's hash
 * is kept.
 */
@Injectable()
export class PairingCodesService {
  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(GatewaysService) private readonly gws: GatewaysService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  /** A new code for what the operator chose; `origin`: where their browser reached the cloud. */
  async create(
    input: AddGatewayInput,
    actorUserId: string,
    origin: string | undefined,
  ): Promise<PairingCode> {
    if (input.replacesId) await this.gws.get(input.replacesId);
    const now = Date.now();
    await this.db
      .delete(gatewayPairingCodes)
      .where(lt(gatewayPairingCodes.expiresAt, new Date(now)));
    const code = newPairingCode();
    const expiresAt = new Date(now + PAIRING_CODE_MINUTES * 60_000);
    await this.db.insert(gatewayPairingCodes).values({
      codeHash: hashPairingCode(code),
      code: input.code ?? null,
      name: input.name ?? null,
      replacesId: input.replacesId ?? null,
      createdBy: actorUserId,
      expiresAt,
    });
    return { code, expiresAt, cloudAddress: this.cloudAddress(origin) };
  }

  /** The code's row, taken (it works once); null: wrong, used or expired. */
  async take(typed: string, fingerprint: string) {
    const [pc] = await this.db
      .update(gatewayPairingCodes)
      .set({ usedAt: new Date() })
      .where(
        and(
          eq(gatewayPairingCodes.codeHash, hashPairingCode(typed)),
          isNull(gatewayPairingCodes.usedAt),
          gt(gatewayPairingCodes.expiresAt, new Date()),
        ),
      )
      .returning();
    if (!pc) {
      await this.audit.record({
        event: 'spoof_attempt',
        detail: { reason: 'pairing-code-invalid', key: shortFingerprint(fingerprint) },
      });
    }
    return pc ?? null;
  }

  /**
   * What the operator types at the gateway beside the code: an address the
   * gateway can reach. The configured one; else where the operator's
   * browser reached the cloud; `localhost` helps no gateway, so then this
   * host's own address in its network.
   */
  private cloudAddress(origin: string | undefined): string {
    if (env.GATEWAY_CLOUD_ADDRESS) return env.GATEWAY_CLOUD_ADDRESS;
    for (const url of [origin, env.PUBLIC_URL]) {
      if (url && !isLocalUrl(url)) return url;
    }
    for (const list of Object.values(networkInterfaces())) {
      const a = list?.find((x) => x.family === 'IPv4' && !x.internal);
      if (a) return `http://${a.address}:${env.BACKEND_PORT}`;
    }
    return env.PUBLIC_URL;
  }
}

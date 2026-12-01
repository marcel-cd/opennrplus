// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import { eq, isNotNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { NetworkService } from '../gateways/network.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';

/**
 * The joined nodes to every gateway, on the retained `tb/<gw>/devices/roster`
 * (EUI-64, serial, hardware model, Long RD ID): the gateway names a node by
 * its EUI-64 with it. Published after every change; best-effort per gateway,
 * the next change heals a failed publish.
 */
@Injectable()
export class RosterService {
  private readonly log = new Logger('Roster');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(NetworkService) private readonly network: NetworkService,
  ) {}

  async publishNetworkRoster(): Promise<void> {
    const generatedAt = new Date();
    try {
      const [all, roster, net] = await Promise.all([
        this.db.select({ code: gateways.code }).from(gateways).where(isNotNull(gateways.code)),
        this.rows(),
        this.network.ensureRow(),
      ]);
      for (const g of all) {
        try {
          await this.publisher.publishDevicesRoster(g.code, {
            networkId: net.id,
            generatedAt,
            devices: roster.map((r) => ({
              eui64Hex: Buffer.from(r.eui64).toString('hex'),
              serial: r.serial ?? undefined,
              hwModel: r.hwModel ?? undefined,
              longRdId: r.longRdId ?? undefined,
            })),
          });
        } catch (err) {
          this.log.warn(`roster to ${g.code} failed: ${(err as Error).message}`);
        }
      }
    } catch (err) {
      this.log.warn(`roster republish failed: ${(err as Error).message}`);
    }
  }

  /** Every joined node. */
  private rows() {
    return this.db
      .select({
        eui64: nodeRegistry.eui64,
        serial: nodeRegistry.serial,
        hwModel: nodeRegistry.hwModel,
        longRdId: nodeRegistry.longRdId,
      })
      .from(nodeRegistry)
      .where(eq(nodeRegistry.claimState, 'committed'));
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import { and, eq, isNotNull, isNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { NetworkService } from '../gateways/network.service.js';
import { SettingsService } from '../gateways/settings.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { buildNetworkConfig } from './network-config.build.js';

/**
 * The network configuration to the gateways (rule C2, plan 2.4): the
 * retained NetworkConfig on tb/<gw>/network, published at a gateway's
 * enrol, when it comes online, and to every gateway on a change.
 */
@Injectable()
export class NetworkConfigService implements OnModuleInit {
  private readonly log = new Logger('NetworkConfig');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(SettingsService) private readonly settings: SettingsService,
  ) {}

  onModuleInit(): void {
    this.gateways.setLifecycleListener({
      enrolled: async (id) => {
        await this.publishFor(id);
      },
      online: async (id) => {
        await this.publishFor(id);
      },
    });
  }

  /** To one gateway (by id); nothing before the network keys and its Long RD ID exist. */
  async publishFor(gatewayId: string): Promise<boolean> {
    const [gw] = await this.db
      .select({ id: gateways.id, code: gateways.code, longRdId: gateways.longRdId })
      .from(gateways)
      .where(eq(gateways.id, gatewayId))
      .limit(1);
    return gw ? this.publish(gw.id, gw.code, gw.longRdId) : false;
  }

  /** To every enrolled gateway; how many got it. */
  async publishAll(): Promise<number> {
    const rows = await this.db
      .select({ id: gateways.id, code: gateways.code, longRdId: gateways.longRdId })
      .from(gateways)
      .where(and(isNotNull(gateways.longRdId), isNull(gateways.revokedAt)));
    let n = 0;
    for (const r of rows) n += (await this.publish(r.id, r.code, r.longRdId)) ? 1 : 0;
    return n;
  }

  private async publish(id: string, code: string, longRdId: number | null): Promise<boolean> {
    const params = await this.network.read();
    if (!params || longRdId == null) return false;
    const config = await this.network.config();
    // The join servers' part (plan 3.4c): the same join key at every
    // gateway, a block of Long RD IDs of its own.
    const join = {
      joinKey: await this.network.joinKey(),
      block: await this.network.gatewayBlock(id),
    };
    this.publisher.publishNetworkConfig(
      code,
      buildNetworkConfig(
        params,
        config,
        longRdId,
        new Date(),
        join,
        await this.settings.keyNames(),
      ),
    );
    // Never log the keys.
    this.log.log(
      `network config v${config.version} to ${code}: Network ID 0x${params.networkId
        .toString(16)
        .padStart(8, '0')}, sink 0x${longRdId.toString(16).padStart(8, '0')}, channel ${
        config.channel ?? "the file's"
      }, ${Object.keys(config.mac).length} MAC key(s) set, Long RD ID block ${join.block ?? 'none'}`,
    );
    return true;
  }
}

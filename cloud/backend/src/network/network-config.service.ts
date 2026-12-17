// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import { and, eq, isNull, ne } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { blockRange } from '../gateways/join-network.js';
import { NetworkService, toConfig, toParams } from '../gateways/network.service.js';
import { followersOf, ownerId } from '../gateways/network-followers.js';
import { SettingsService } from '../gateways/settings.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { buildNetworkConfig, type NetworkPart, roleOf } from './network-config.build.js';

type GatewayRef = { id: string; code: string; longRdId: number | null };

/**
 * The NetworkConfig to the gateways (rules C2, J3): retained on
 * tb/<gw>/network, by each gateway's role — to the one that runs the
 * network its settings and the requests for new keys, to the others the
 * network it runs. Published at a gateway's enrol, when it comes online,
 * to every gateway on a change of the settings, to the owner on a request,
 * to the followers when the owner's network changed.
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
    this.gateways.addLifecycleListener({
      enrolled: async (id) => {
        await this.publishFor(id);
      },
      online: async (id) => {
        await this.publishFor(id);
        await this.tellOwner(id);
      },
      offline: async (id) => {
        await this.tellOwner(id);
      },
    });
  }

  /** A follower came or went: the owner learns how many it reaches (K2). */
  private async tellOwner(gatewayId: string): Promise<void> {
    const owner = await ownerId(this.db);
    if (owner && owner !== gatewayId) await this.publishFor(owner);
  }

  /** To one gateway (by id); false while it has nothing to get yet. */
  async publishFor(gatewayId: string): Promise<boolean> {
    const [gw] = await this.db
      .select({ id: gateways.id, code: gateways.code, longRdId: gateways.longRdId })
      .from(gateways)
      .where(eq(gateways.id, gatewayId))
      .limit(1);
    return gw ? this.publish(gw) : false;
  }

  /** To every gateway (a change of the settings); how many got it. */
  async publishAll(): Promise<number> {
    return this.publishTo(isNull(gateways.revokedAt));
  }

  /** To every gateway but the owner (its network changed); how many got it. */
  async publishFollowers(ownerId: string): Promise<number> {
    return this.publishTo(and(isNull(gateways.revokedAt), ne(gateways.id, ownerId)));
  }

  private async publishTo(where: ReturnType<typeof and>): Promise<number> {
    const rows = await this.db
      .select({ id: gateways.id, code: gateways.code, longRdId: gateways.longRdId })
      .from(gateways)
      .where(where);
    let n = 0;
    for (const r of rows) n += (await this.publish(r)) ? 1 : 0;
    return n;
  }

  private async publish(gw: GatewayRef): Promise<boolean> {
    const row = await this.network.ensureRow();
    const config = toConfig(row);
    const params = toParams(row);
    // A new board takes the owner's sink too: without it there is nothing to restore.
    const role = roleOf(gw.id, config, params?.sinkLongRdId != null);
    const net = role === 'owner' || !params ? null : await this.place(gw, role, params);
    const followers = role === 'owner' ? await followersOf(this.db, gw.id) : undefined;
    const msg = buildNetworkConfig(
      role,
      config,
      new Date(),
      net,
      await this.settings.known(),
      followers,
    );
    if (!msg) return false;
    this.publisher.publishNetworkConfig(gw.code, msg);
    // Never log the keys.
    const where = net
      ? `Network ID 0x${net.params.networkId.toString(16).padStart(8, '0')}, sink 0x${net.sinkLongRdId
          .toString(16)
          .padStart(
            8,
            '0',
          )}, Long RD IDs ${net.range ? `0x${net.range.first.toString(16)}..` : 'none'}`
      : `${config.rekeyRequests} key request(s)`;
    this.log.log(
      `network config v${config.version} to ${gw.code} as ${role}: ${where}, channel ${
        config.channel ?? "the file's"
      }, ${Object.keys(config.mac).length} MAC key(s) set`,
    );
    return true;
  }

  /**
   * The gateway's place in the owner's network: a new board takes the
   * owner's own sink and range; a follower gets its own from the cloud's
   * counter and blocks (kept apart from the owner's, network-state.service.ts).
   */
  private async place(
    gw: GatewayRef,
    role: 'follower' | 'restore',
    params: NonNullable<ReturnType<typeof toParams>>,
  ): Promise<NetworkPart | null> {
    if (role === 'restore') {
      return params.sinkLongRdId != null
        ? { params, sinkLongRdId: params.sinkLongRdId, range: params.range }
        : null;
    }
    const sink = gw.longRdId ?? (await this.network.gatewayLongRdId(gw.id));
    if (sink == null) return null;
    const block = await this.network.gatewayBlock(gw.id);
    return { params, sinkLongRdId: sink, range: block != null ? blockRange(block) : null };
  }
}

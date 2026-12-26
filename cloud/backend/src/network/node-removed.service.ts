// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { NetworkService } from '../gateways/network.service.js';
import { followersOf, ownerId } from '../gateways/network-followers.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { NetworkConfigService } from './network-config.service.js';

/**
 * A joined node was released or blocked: removing a node always changes
 * the network's keys (K2). The gateway that runs the network starts the
 * change itself when it takes the node out of its registry on the roster
 * (J3). A node it never admitted is only in a follower's: then the owner
 * is asked, as if the operator had asked.
 */
@Injectable()
export class NodeRemovedService {
  private readonly log = new Logger('NodeRemoved');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(NetworkConfigService) private readonly config: NetworkConfigService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  /** `at`: the gateway that took it out itself (its page, its shell), if one did. */
  async removed(
    eui64: Uint8Array,
    why: string,
    actorUserId: string | null,
    at?: string,
  ): Promise<void> {
    const owner = await ownerId(this.db);
    if (!owner || at === owner || (await followersOf(this.db, owner)).count === 0) return;
    const [row] = await this.db
      .select({ by: nodeRegistry.admittedByGatewayId, state: nodeRegistry.claimState })
      .from(nodeRegistry)
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64)))
      .limit(1);
    // In the owner's registry: it starts one. Not a node a follower took
    // out that was no member here: the owner had it in an earlier time only.
    if (row?.by === owner && !(at && row.state !== 'committed')) return;
    const requests = await this.network.requestRekey();
    if (requests == null) return;
    await this.audit.record({
      gatewayId: owner,
      event: 'network_rekey',
      detail: { phase: 'requested', requests, reason: why, actorUserId },
    });
    this.log.log(`${why}: the owner is asked for new keys (request ${requests})`);
    await this.config.publishFor(owner);
    this.realtime.publishCacheInvalidate(['network']);
  }
}

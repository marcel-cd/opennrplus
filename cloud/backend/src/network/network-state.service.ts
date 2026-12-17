// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { DecodedNetworkState } from '@opennrplus/shared/mqtt/encoding';
import { and, eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { network } from '../db/schema/network.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { NetworkService } from '../gateways/network.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { sealNetwork } from '../secrets/network-secrets.js';
import { SecretBox } from '../secrets/secret-box.js';
import { NetworkConfigService } from './network-config.service.js';
import { blockOf, networkChanged, stateProblem, stateToRow } from './network-state.rules.js';

/** The gateways' Long RD IDs (gateways_long_rd_id_range), the counter's end. */
const LONG_RD_ID_MAX = 0xefff;

/**
 * The network as the gateway that runs it reports it (NetworkState on
 * tb/<gw>/network/state; doc/architecture.org J3): the network row mirrors
 * it — what the cloud shows, gives the gateways that follow (they get a new
 * NetworkConfig when its network changed, a key change's pairs too: K2),
 * and keeps for a replacement board. Only from the owner: another
 * gateway's is dropped. While a new board of the owner restores the
 * network, one with another Network ID is its own fresh network: dropped.
 */
@Injectable()
export class NetworkStateService {
  private readonly log = new Logger('NetworkState');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(NetworkConfigService) private readonly config: NetworkConfigService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(SecretBox) private readonly box: SecretBox,
  ) {}

  /** True when the row took it. */
  async onState(gatewayId: string, code: string, s: DecodedNetworkState): Promise<boolean> {
    const row = await this.network.ensureRow();
    const id = `0x${s.networkId.toString(16).padStart(8, '0')}`;
    if (row.ownerGatewayId !== gatewayId) {
      this.log.warn(`network state from ${code}, which does not run the network: dropped`);
      return false;
    }
    const problem = stateProblem(s);
    if (problem) {
      this.log.warn(`network state from ${code} dropped: ${problem}`);
      return false;
    }
    if (row.ownerRestoring && row.networkId != null && s.networkId !== row.networkId) {
      this.log.log(`${code} runs Network ID ${id}, not the one it restores yet: dropped`);
      return false;
    }
    const restored = row.ownerRestoring;
    const now = new Date();
    const patch = stateToRow(s, now);
    const changed = networkChanged(row, patch);
    await this.db
      .update(network)
      .set({
        // The keys kept encrypted, bound to this row (secrets/secret-box.ts).
        ...sealNetwork(this.box, row.id, patch),
        ownerRestoring: false,
        // Every request the gateway took is counted, so the operator's next
        // one is above it; a new board counts from its own.
        rekeyRequests: restored ? s.rekeyRequests : Math.max(row.rekeyRequests, s.rekeyRequests),
        ...(changed ? { configVersion: sql`${network.configVersion} + 1` } : {}),
        updatedAt: now,
      })
      .where(and(eq(network.singleton, 1), eq(network.ownerGatewayId, gatewayId)));
    await this.placeOwner(gatewayId, code, s);

    if ((row.rekeyPhase ?? null) !== (patch.rekeyPhase ?? null)) {
      await this.audit.record({
        gatewayId,
        event: 'network_rekey',
        detail: { phase: patch.rekeyPhase ?? 'done', keyIndex: s.keyIndex, reason: s.reason },
      });
    }
    if (restored) {
      await this.audit.record({ gatewayId, event: 'network_restored', detail: { code } });
      this.log.log(`${code} restored Network ID ${id}: it runs it from now on`);
      await this.config.publishFor(gatewayId); // OWNER from now on
    }
    if (changed) await this.config.publishFollowers(gatewayId);
    this.realtime.publishCacheInvalidate(['network']);
    // Never log the keys.
    this.log.log(
      `network state from ${code}: Network ID ${id}, Key Index ${s.keyIndex}, key change ${
        s.phase === 'none' ? 'none' : `${s.phase} (${s.reason})`
      }, ${s.nodes} node(s)${changed ? ', to the followers' : ''}`,
    );
    return true;
  }

  /**
   * The owner's sink and block on its gateway row, and the counter above its
   * sink: a follower's own Long RD ID and block never meet them. One another
   * gateway holds already is left (logged).
   */
  private async placeOwner(gatewayId: string, code: string, s: DecodedNetworkState): Promise<void> {
    const sink = s.sinkLongRdId;
    if (sink >= 1 && sink <= LONG_RD_ID_MAX) {
      const r = await this.db.execute(sql`
        UPDATE gateways SET long_rd_id = ${sink}
        WHERE id = ${gatewayId} AND long_rd_id IS DISTINCT FROM ${sink}
          AND NOT EXISTS (SELECT 1 FROM gateways WHERE long_rd_id = ${sink} AND id <> ${gatewayId})`);
      await this.db.execute(sql`
        UPDATE network SET next_long_rd_id = GREATEST(next_long_rd_id, ${sink + 1})
        WHERE singleton = 1`);
      if (r.rowCount === 0) await this.held(code, 'long_rd_id', sink, gatewayId);
    }
    const block = blockOf(s.longRdFirst, s.longRdLast);
    if (block == null) return;
    const r = await this.db.execute(sql`
      UPDATE gateways SET long_rd_block = ${block}
      WHERE id = ${gatewayId} AND long_rd_block IS DISTINCT FROM ${block}
        AND NOT EXISTS (SELECT 1 FROM gateways WHERE long_rd_block = ${block} AND id <> ${gatewayId})`);
    if (r.rowCount === 0) await this.held(code, 'long_rd_block', block, gatewayId);
  }

  /** Nothing changed, or another gateway has it: only the latter is said. */
  private async held(
    code: string,
    column: 'long_rd_id' | 'long_rd_block',
    value: number,
    gatewayId: string,
  ): Promise<void> {
    const other = await this.db.execute<{ code: string }>(
      sql`SELECT code FROM gateways WHERE ${sql.identifier(column)} = ${value} AND id <> ${gatewayId}`,
    );
    const by = other.rows[0]?.code;
    if (by) this.log.warn(`${code} runs the network with ${column} ${value}, which ${by} holds`);
  }
}

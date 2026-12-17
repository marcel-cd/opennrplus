// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable } from '@nestjs/common';
import { eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import {
  type NodeRegistryShown,
  nodeRegistry,
  nodeRegistryShown,
} from '../db/schema/node-registry.js';
import { NodeRemovedService } from '../network/node-removed.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { NO_JOIN_RECORD } from './join-record.rules.js';
import { RosterService } from './roster.service.js';

/** A pending or blocked row, with the code of the gateway it asked at last. */
export type PendingRow = NodeRegistryShown & { gatewayCode: string | null };

const ASKED_AT = sql<string | null>`(
  SELECT g.code FROM join_log l JOIN gateways g ON g.id = l.gateway_id
  WHERE l.eui64 = ${nodeRegistry.eui64} AND l.event = 'pending'
  ORDER BY l.received_at DESC, l.seq DESC LIMIT 1)`;

/**
 * The operator's decisions on joins (doc/architecture.org J2, Remote): a
 * node waiting as `pending_admin` is approved, any node blocked. The
 * gateways learn them with the roster: an approved node is
 * admitted with the key it asked with, a blocked one refused and taken out
 * of their registries. Nothing here talks to a node.
 */
@Injectable()
export class ApprovalsService {
  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(RosterService) private readonly roster: RosterService,
    @Inject(NodeRemovedService) private readonly nodeRemoved: NodeRemovedService,
  ) {}

  /**
   * Nodes needing the operator: `pending_admin` to act on, `blocked` to look
   * into; each with the gateway it asked at last (its join log's newest
   * `pending` entry).
   */
  async listPending(): Promise<PendingRow[]> {
    return this.db
      .select({ ...nodeRegistryShown, gatewayCode: ASKED_AT })
      .from(nodeRegistry)
      .where(sql`${nodeRegistry.claimState} IN ('pending_admin','blocked')`)
      .orderBy(sql`${nodeRegistry.claimStateChangedAt} DESC`);
  }

  async approve(
    eui64: Uint8Array,
  ): Promise<
    { ok: true; row: NodeRegistryShown } | { ok: false; reason: 'not_found' | 'wrong_state' }
  > {
    const row = await this.read(eui64);
    if (!row) return { ok: false, reason: 'not_found' };
    if (row.claimState !== 'pending_admin') return { ok: false, reason: 'wrong_state' };
    await this.db
      .update(nodeRegistry)
      .set({ adminApproved: true, updatedAt: new Date() })
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64)));
    await this.changed();
    return { ok: true, row: { ...row, adminApproved: true } };
  }

  async reject(
    eui64: Uint8Array,
    reason: string,
  ): Promise<{ ok: true; row: NodeRegistryShown } | { ok: false; reason: 'not_found' }> {
    const row = await this.read(eui64);
    if (!row) return { ok: false, reason: 'not_found' };
    const now = new Date();
    await this.db
      .update(nodeRegistry)
      .set({
        claimState: 'blocked',
        claimStateChangedAt: now,
        blockedReason: reason,
        // Out of the network: the record of its join is of no use.
        ...NO_JOIN_RECORD,
        updatedAt: now,
      })
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64)));
    // A joined node holds the network's MAC keys: the gateway that runs the
    // network changes them when it takes the node out on the roster (J3, K2);
    // a node only a follower held: ask it.
    await this.changed();
    if (row.claimState === 'committed') {
      await this.nodeRemoved.removed(
        eui64,
        `node ${row.serial ?? Buffer.from(eui64).toString('hex')} blocked`,
        null,
      );
    }
    return { ok: true, row: { ...row, claimState: 'blocked', blockedReason: reason } };
  }

  private async read(eui64: Uint8Array): Promise<NodeRegistryShown | null> {
    const [row] = await this.db
      .select(nodeRegistryShown)
      .from(nodeRegistry)
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64)))
      .limit(1);
    return row ?? null;
  }

  /** The operator's lists of joins and registered nodes, the gateways' roster. */
  private async changed(): Promise<void> {
    this.realtime.publishCacheInvalidate(['pending-claims']);
    this.realtime.publishCacheInvalidate(['registered-nodes']);
    await this.roster.publishNetworkRoster();
  }
}

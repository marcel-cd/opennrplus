// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';
import {
  Inject,
  Injectable,
  Logger,
  type OnApplicationBootstrap,
  type OnModuleDestroy,
} from '@nestjs/common';
import { and, eq, isNull, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { network } from '../db/schema/network.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { type NetworkConfigRow, NetworkService } from '../gateways/network.service.js';
import { registryDeviceCode } from '../nodes/registry-code.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { NetworkConfigService } from './network-config.service.js';
import { rekeyTimes } from './rekey.view.js';

const TICK_MS = 5_000;

/**
 * The rekey (doc/architecture.org K2, plan 01 5.5): the network's MAC keys
 * change by Key Index (TS 103 636-4 6.4.3.1), in phases, each one a new
 * NetworkConfig to every gateway:
 *  1. handing out — the next pair (index + 1 mod 4) beside the current
 *     one; the join servers give it to their nodes, which seal with it at
 *     once (the gateways open with both);
 *  2. as soon as every joined node holds it (their gateways report it), at
 *     the latest after `rekey.switch_s`: the gateways seal with it, the old
 *     pair is only opened (`rekey.grace_s`) — and a node late with it is
 *     still sealed to with the pair it uses, so it can get it then;
 *  3. done — the old pair goes: a node without the new one (removed, or
 *     it missed it) no longer reaches the network.
 * Started by the operator and by every release or block of a joined node.
 * The phase lives in the network row, so a restart carries on.
 */
@Injectable()
export class RekeyService implements OnApplicationBootstrap, OnModuleDestroy {
  private readonly log = new Logger('Rekey');
  private timer: NodeJS.Timeout | null = null;
  private busy = false;

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(NetworkConfigService) private readonly config: NetworkConfigService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  onApplicationBootstrap(): void {
    this.timer = setInterval(() => void this.tick(), TICK_MS);
  }

  onModuleDestroy(): void {
    if (this.timer) clearInterval(this.timer);
  }

  /** Start one (or start over: a new next pair, its time from now). */
  async start(reason: string, actorUserId: string | null): Promise<NetworkConfigRow | null> {
    const row = await this.network.ensureRow();
    if (row.networkId == null || row.macIntegrityKey == null) return null; // no keys yet
    if (row.rekeyPhase === 'grace') await this.finish(); // the old one goes now
    const now = new Date();
    const next = (row.keyIndex + 1) % 4;
    await this.db
      .update(network)
      .set({
        otherKeyIndex: next,
        otherIntegrityKey: randomBytes(16),
        otherCipherKey: randomBytes(16),
        rekeyPhase: 'handing_out',
        rekeyPhaseAt: now,
        rekeyReason: reason,
        configVersion: sql`${network.configVersion} + 1`,
        updatedAt: now,
      })
      .where(eq(network.singleton, 1));
    await this.audit.record({
      gatewayId: null,
      event: 'network_rekey',
      detail: { phase: 'handing_out', keyIndex: next, reason, actorUserId },
    });
    this.log.log(`rekey: Key Index ${next} handed out (${reason})`);
    return this.changed();
  }

  /** Move a phase on when its time is up (every TICK_MS). */
  async tick(): Promise<void> {
    if (this.busy) return;
    this.busy = true;
    try {
      const c = await this.network.config();
      if (!c.rekey) return;
      const { switchS, graceS } = rekeyTimes(c.mac);
      const age = (Date.now() - c.rekey.phaseAt.getTime()) / 1000;
      if (c.rekey.phase === 'handing_out' && (age >= switchS || (await this.allHold()))) {
        await this.switchOver();
      } else if (c.rekey.phase === 'grace' && age >= graceS) await this.finish();
    } catch (err) {
      this.log.warn(`rekey tick failed: ${(err as Error).message}`);
    } finally {
      this.busy = false;
    }
  }

  /** Every joined node holds the next pair (JoinNode CHANGE_KEYS from its gateway). */
  private async allHold(): Promise<boolean> {
    const row = await this.network.ensureRow();
    if (row.otherKeyIndex == null) return false;
    const [r] = await this.db
      .select({ n: sql<number>`count(*)::int` })
      .from(devices)
      .innerJoin(nodeRegistry, eq(registryDeviceCode, devices.code))
      .where(
        and(
          eq(nodeRegistry.claimState, 'committed'),
          isNull(devices.releasedAt),
          sql`${devices.keyIndex} IS DISTINCT FROM ${row.otherKeyIndex}`,
        ),
      );
    return (r?.n ?? 1) === 0;
  }

  /** Phase 2: the gateways seal with the next pair, the old one is opened. */
  private async switchOver(): Promise<void> {
    const row = await this.network.ensureRow();
    if (row.otherKeyIndex == null || !row.otherIntegrityKey || !row.otherCipherKey) return;
    const now = new Date();
    await this.db
      .update(network)
      .set({
        keyIndex: row.otherKeyIndex,
        macIntegrityKey: row.otherIntegrityKey,
        macCipherKey: row.otherCipherKey,
        otherKeyIndex: row.keyIndex,
        otherIntegrityKey: row.macIntegrityKey,
        otherCipherKey: row.macCipherKey,
        rekeyPhase: 'grace',
        rekeyPhaseAt: now,
        configVersion: sql`${network.configVersion} + 1`,
        updatedAt: now,
      })
      .where(eq(network.singleton, 1));
    await this.audit.record({
      gatewayId: null,
      event: 'network_rekey',
      detail: { phase: 'grace', keyIndex: row.otherKeyIndex },
    });
    this.log.log(`rekey: the gateways seal with Key Index ${row.otherKeyIndex}`);
    await this.changed();
  }

  /** Phase 3: the old pair goes. */
  private async finish(): Promise<void> {
    const now = new Date();
    const [row] = await this.db
      .update(network)
      .set({
        otherKeyIndex: null,
        otherIntegrityKey: null,
        otherCipherKey: null,
        rekeyPhase: null,
        rekeyPhaseAt: null,
        configVersion: sql`${network.configVersion} + 1`,
        updatedAt: now,
      })
      .where(eq(network.singleton, 1))
      .returning({ keyIndex: network.keyIndex });
    await this.audit.record({
      gatewayId: null,
      event: 'network_rekey',
      detail: { phase: 'done', keyIndex: row?.keyIndex },
    });
    this.log.log(`rekey: done, only Key Index ${row?.keyIndex} from now on`);
    await this.changed();
  }

  private async changed(): Promise<NetworkConfigRow> {
    const gateways = await this.config.publishAll();
    this.log.log(`rekey: NetworkConfig to ${gateways} gateway(s)`);
    this.realtime.publishCacheInvalidate(['network']);
    return this.network.config();
  }
}

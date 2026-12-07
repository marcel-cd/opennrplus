// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnApplicationBootstrap } from '@nestjs/common';
import type { DeviceRosterEntry, DeviceRosterState } from '@opennrplus/shared';
import { and, eq, isNotNull, isNull, or } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { NetworkService } from '../gateways/network.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { keyFingerprint } from './registry-code.js';

type RosterRow = Pick<
  NodeRegistryRow,
  'eui64' | 'serial' | 'hwModel' | 'longRdId' | 'publicKey' | 'claimState' | 'updatedAt'
>;

/** The gateway keeps this many decided-on nodes besides the joined ones. */
export const ROSTER_DECIDED_MAX = 64;

/** Which of them the gateway gets first when there are more. */
const DECIDED_ORDER: Record<Exclude<DeviceRosterState, 'joined'>, number> = {
  approved: 0,
  blocked: 1,
  known: 2,
};

/**
 * The node registry to every gateway, on the retained
 * `tb/<gw>/devices/roster` (plan 3.4d1, doc/architecture.org J2): the joined
 * nodes (EUI-64, serial, hardware model, Long RD ID), the gateway names a
 * node by its EUI-64 with them; and the ones its join server needs the
 * cloud's decision on — Known (registered by the lab tool, not joined
 * since: `admitted_at` empty), approved (Remote), blocked — the first two
 * with their key's fingerprint. Published after every change, at start,
 * and to a gateway when it is added or comes online (a gateway that was
 * removed has none left at the broker); best-effort per gateway, the next
 * change heals a failed publish.
 */
@Injectable()
export class RosterService implements OnApplicationBootstrap {
  private readonly log = new Logger('Roster');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(GatewaysService) private readonly gatewaysSvc: GatewaysService,
  ) {}

  /** Once at start: a change made straight in the database (factory-cli) reaches the gateways. */
  async onApplicationBootstrap(): Promise<void> {
    this.gatewaysSvc.addLifecycleListener({
      enrolled: (id) => this.publishTo(id),
      online: (id) => this.publishTo(id),
    });
    await this.publishNetworkRoster();
  }

  /** To one gateway (by id). */
  async publishTo(gatewayId: string): Promise<void> {
    const [g] = await this.db
      .select({ code: gateways.code })
      .from(gateways)
      .where(eq(gateways.id, gatewayId));
    if (!g) return;
    const [roster, net] = await Promise.all([this.entries(), this.network.ensureRow()]);
    await this.publisher.publishDevicesRoster(g.code, {
      networkId: net.id,
      generatedAt: new Date(),
      devices: roster,
    });
  }

  async publishNetworkRoster(): Promise<void> {
    const generatedAt = new Date();
    try {
      const [all, roster, net] = await Promise.all([
        this.db.select({ code: gateways.code }).from(gateways).where(isNotNull(gateways.code)),
        this.entries(),
        this.network.ensureRow(),
      ]);
      for (const g of all) {
        try {
          await this.publisher.publishDevicesRoster(g.code, {
            networkId: net.id,
            generatedAt,
            devices: roster,
          });
        } catch (err) {
          this.log.warn(`roster to ${g.code} failed: ${(err as Error).message}`);
        }
      }
    } catch (err) {
      this.log.warn(`roster republish failed: ${(err as Error).message}`);
    }
  }

  /** The joined nodes, then the decided-on ones up to ROSTER_DECIDED_MAX. */
  async entries(): Promise<DeviceRosterEntry[]> {
    const rows = await this.db
      .select({
        eui64: nodeRegistry.eui64,
        serial: nodeRegistry.serial,
        hwModel: nodeRegistry.hwModel,
        longRdId: nodeRegistry.longRdId,
        publicKey: nodeRegistry.publicKey,
        claimState: nodeRegistry.claimState,
        updatedAt: nodeRegistry.updatedAt,
      })
      .from(nodeRegistry)
      .where(
        or(
          eq(nodeRegistry.claimState, 'committed'),
          eq(nodeRegistry.claimState, 'blocked'),
          and(
            eq(nodeRegistry.claimState, 'unclaimed'),
            isNotNull(nodeRegistry.publicKey),
            isNull(nodeRegistry.admittedAt),
          ),
          and(
            eq(nodeRegistry.claimState, 'pending_admin'),
            eq(nodeRegistry.adminApproved, true),
            isNotNull(nodeRegistry.publicKey),
          ),
        ),
      );
    const joined = rows.filter((r) => r.claimState === 'committed').map((r) => entry(r, 'joined'));
    const decided = rows
      .filter((r) => r.claimState !== 'committed')
      .map((r) => ({ r, state: decidedState(r) }))
      .sort(
        (a, b) =>
          DECIDED_ORDER[a.state] - DECIDED_ORDER[b.state] ||
          b.r.updatedAt.getTime() - a.r.updatedAt.getTime(),
      );
    if (decided.length > ROSTER_DECIDED_MAX) {
      this.log.warn(
        `${decided.length} Known, approved or blocked nodes: the gateways get the first ${ROSTER_DECIDED_MAX}`,
      );
    }
    return [
      ...joined,
      ...decided.slice(0, ROSTER_DECIDED_MAX).map(({ r, state }) => entry(r, state)),
    ];
  }
}

function decidedState(r: RosterRow): Exclude<DeviceRosterState, 'joined'> {
  if (r.claimState === 'blocked') return 'blocked';
  return r.claimState === 'pending_admin' ? 'approved' : 'known';
}

function entry(r: RosterRow, state: DeviceRosterState): DeviceRosterEntry {
  const withKey = (state === 'known' || state === 'approved') && r.publicKey !== null;
  return {
    eui64Hex: Buffer.from(r.eui64).toString('hex'),
    serial: r.serial ?? undefined,
    hwModel: r.hwModel ?? undefined,
    longRdId: state === 'joined' ? (r.longRdId ?? undefined) : undefined,
    state,
    ...(withKey && r.publicKey ? { keyFpHex: keyFingerprint(r.publicKey) } : {}),
  };
}

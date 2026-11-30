// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { and, eq, isNotNull, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeMgmtCommands } from '../db/schema/node-mgmt.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { allocateLongRdId } from '../gateways/long-rd-id.js';
import { encodeReplayBitmap, type ReplayState } from './oscore-codec.js';

/** The network's address counter is used up; the join is refused. */
export class LongRdIdExhausted extends Error {}

/**
 * What the JRC reads and writes in the registry (`jrc.service.ts` holds
 * the claim state machine): lookups, the replay window, the commit with
 * the node's address, the roster rows.
 */
export class JrcStore {
  constructor(private readonly db: Db) {}

  // ── Persistence ───────────────────────────────────────────────────

  async readByEui64(eui64: Uint8Array): Promise<NodeRegistryRow | null> {
    const [row] = await this.db
      .select()
      .from(nodeRegistry)
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64)))
      .limit(1);
    return row ?? null;
  }

  /**
   * By OSCORE kid = low 7 bytes of the identity EUI-64 (wire contract).
   * Collision-free in practice: 56 bits, colliding only across OUIs.
   */
  async readByOscoreKid(kid: Uint8Array): Promise<NodeRegistryRow | null> {
    const [row] = await this.db
      .select()
      .from(nodeRegistry)
      .where(sql`substring(${nodeRegistry.eui64} from 2 for 7) = ${Buffer.from(kid)}`)
      .limit(1);
    return row ?? null;
  }

  async gatewayKnown(gatewayCode: string): Promise<boolean> {
    const [g] = await this.db
      .select({ id: gateways.id })
      .from(gateways)
      .where(eq(gateways.code, gatewayCode))
      .limit(1);
    return !!g;
  }

  /** Replay-window advance only (the usual repeat poll). */
  async persistReplay(serial: string, replay: ReplayState): Promise<void> {
    await this.persistAfterCheck(serial, replay, {});
  }

  /** Replay-window advance plus a state change, in one UPDATE. */
  async persistAfterCheck(
    serial: string,
    replay: ReplayState,
    patch: { claimState?: NodeRegistryRow['claimState']; blockedReason?: string | null },
  ): Promise<void> {
    const set: Partial<typeof nodeRegistry.$inferInsert> = {
      oscoreReplayHighWater: replay.highWater,
      oscoreReplayBitmap: encodeReplayBitmap(replay.bitmap),
      updatedAt: new Date(),
    };
    if (patch.claimState !== undefined) {
      set.claimState = patch.claimState;
      set.claimStateChangedAt = new Date();
    }
    if (patch.blockedReason !== undefined) set.blockedReason = patch.blockedReason;
    await this.db.update(nodeRegistry).set(set).where(eq(nodeRegistry.serial, serial));
  }
  /**
   * One transaction: flip to committed (on the first commit only), give the
   * node its Long RD ID (kept on re-polls), persist the replay window,
   * upsert the `devices` row. Throws `LongRdIdExhausted` (nothing written)
   * when the counter is used up.
   */
  async commitState(
    row: NodeRegistryRow,
    replay: ReplayState,
    transitionToCommitted: boolean,
  ): Promise<number> {
    return this.db.transaction(async (tx) => {
      const set: Partial<typeof nodeRegistry.$inferInsert> = {
        oscoreReplayHighWater: replay.highWater,
        oscoreReplayBitmap: encodeReplayBitmap(replay.bitmap),
        updatedAt: new Date(),
      };
      if (transitionToCommitted) {
        set.claimState = 'committed';
        set.claimStateChangedAt = new Date();
      }
      // Locked, so two concurrent polls can't both allocate.
      const [current] = await tx
        .select({ longRdId: nodeRegistry.longRdId })
        .from(nodeRegistry)
        .where(eq(nodeRegistry.serial, row.serial))
        .for('update');
      let longRdId = current?.longRdId ?? null;
      if (longRdId == null) {
        longRdId = await allocateLongRdId(tx);
        if (longRdId == null) throw new LongRdIdExhausted();
        set.longRdId = longRdId;
      }
      await tx.update(nodeRegistry).set(set).where(eq(nodeRegistry.serial, row.serial));
      await tx
        .insert(devices)
        .values({ code: row.serial, hwModel: row.hwModel })
        .onConflictDoUpdate({
          target: devices.code,
          // A released node coming back revives its row, history included.
          set: { hwModel: row.hwModel, releasedAt: null, updatedAt: new Date() },
        });
      return longRdId;
    });
  }

  /**
   * Every committed node, plus every released node whose UNPROVISION is
   * still open: it keeps its retired address until it wipes, and the
   * gateway can only reach it (and attribute its answer) through that.
   */
  async rosterDevices() {
    const cols = {
      eui64: nodeRegistry.eui64,
      serial: nodeRegistry.serial,
      hwModel: nodeRegistry.hwModel,
    };
    const [committed, releasing] = await Promise.all([
      this.db
        .select({ ...cols, longRdId: nodeRegistry.longRdId })
        .from(nodeRegistry)
        .where(eq(nodeRegistry.claimState, 'committed')),
      this.db
        .select({ ...cols, longRdId: nodeMgmtCommands.longRdId })
        .from(nodeMgmtCommands)
        .innerJoin(nodeRegistry, eq(nodeRegistry.serial, nodeMgmtCommands.serial))
        .where(and(eq(nodeMgmtCommands.status, 'pending'), isNotNull(nodeMgmtCommands.longRdId))),
    ]);
    const live = new Set(committed.map((r) => r.serial));
    return [...committed, ...releasing.filter((r) => !live.has(r.serial))];
  }
}

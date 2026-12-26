// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { JoinLogUplink, JoinNodeUplink } from '@opennrplus/shared';
import { and, eq, isNotNull, isNull, ne } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { joinLog } from '../db/schema/join-log.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { NodeRemovedService } from '../network/node-removed.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { NO_JOIN_RECORD } from './join-record.rules.js';
import { JoinRecordService } from './join-record.service.js';
import { deviceCodeOf } from './registry-code.js';
import { RosterService } from './roster.service.js';

/** What a report changed, for the caller (the ingress's device cache). */
export interface JoinNodeOutcome {
  changed: boolean;
  /** The node's device was released (its cache entry goes). */
  released: boolean;
}

/**
 * The gateways' join reports (`tb/<gw>/gw/join`): the gateway's
 * join server decided, the cloud keeps the record. A node admitted or
 * joined again becomes `committed` with its public key, Long RD ID and how
 * it came in, and gets its device (so its data is no longer shed); one
 * removed at the gateway is released, and what was decided on it before
 * counts no more. A sync (after the gateway's connect)
 * fills in what the cloud missed, but never undoes the operator: a node
 * released or blocked here stays so (the gateways drop it). A
 * node that asked while joining was open for the operator waits as
 * `pending_admin` with the key it asked with. Each join log
 * entry is kept once. The record of a joined node's join that a report
 * carries, and a gateway's question for one: JoinRecordService.
 */
@Injectable()
export class JoinReportService {
  private readonly log = new Logger('JoinReport');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RosterService) private readonly roster: RosterService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(JoinRecordService) private readonly records: JoinRecordService,
    @Inject(NodeRemovedService) private readonly nodeRemoved: NodeRemovedService,
  ) {}

  async onNode(
    gatewayId: string,
    gatewayCode: string,
    n: JoinNodeUplink,
  ): Promise<JoinNodeOutcome> {
    const eui64 = Buffer.from(n.eui64Hex, 'hex');
    const [row] = await this.db
      .select()
      .from(nodeRegistry)
      .where(eq(nodeRegistry.eui64, eui64))
      .limit(1);
    if (n.change === 'need') {
      await this.records.need({ id: gatewayId, code: gatewayCode }, n, row);
      return { changed: false, released: false };
    }
    if (n.change === 'keys' || n.change === 'record') {
      if (n.change === 'keys') await this.keys(n, eui64, row);
      // The record of a joined node only: one released here has none.
      if (row?.claimState === 'committed') await this.records.reported(gatewayCode, n, row);
      return { changed: false, released: false };
    }
    const outcome =
      n.change === 'removed'
        ? await this.removed(gatewayId, eui64, row)
        : n.change === 'pending'
          ? await this.pending(n, eui64, row)
          : await this.admitted(gatewayId, gatewayCode, n, eui64, row);
    if (outcome.changed) {
      this.log.log(`gateway ${gatewayCode}: node ${n.eui64Hex} ${n.change}`);
      // A node that asks, one admitted after its approval: the joining
      // panel's list of nodes that ask follows at once.
      this.realtime.publishCacheInvalidate(['pending-claims']);
      this.realtime.publishCacheInvalidate(['registered-nodes']);
      this.realtime.publishCacheInvalidate(['devices']);
      await this.roster.publishNetworkRoster();
    }
    return outcome;
  }

  /** The Key Index of the MAC keys the node holds now: on its device. */
  private async keys(
    n: JoinNodeUplink,
    eui64: Buffer,
    row: NodeRegistryRow | undefined,
  ): Promise<void> {
    const code = deviceCodeOf({ serial: row?.serial ?? null, eui64 });
    const updated = await this.db
      .update(devices)
      .set({ keyIndex: n.keyIndex, updatedAt: new Date() })
      .where(eq(devices.code, code))
      .returning({ id: devices.id });
    if (updated.length > 0) {
      this.log.log(`node ${n.eui64Hex}: holds the MAC keys under Key Index ${n.keyIndex}`);
      this.realtime.publishCacheInvalidate(['devices']);
    }
  }

  async onLog(gatewayId: string, l: JoinLogUplink): Promise<void> {
    const inserted = await this.db
      .insert(joinLog)
      .values({
        gatewayId,
        seq: l.seq,
        t: l.t,
        event: l.event,
        eui64: l.eui64Hex ? Buffer.from(l.eui64Hex, 'hex') : null,
        detail: l.detail,
        reason: l.reason ?? null,
        how: l.how ?? null,
      })
      .onConflictDoNothing()
      .returning({ seq: joinLog.seq });
    if (inserted.length > 0) this.realtime.publishCacheInvalidate(['join-log']);
  }

  private async admitted(
    gatewayId: string,
    gatewayCode: string,
    n: JoinNodeUplink,
    eui64: Buffer,
    row: NodeRegistryRow | undefined,
  ): Promise<JoinNodeOutcome> {
    const code = deviceCodeOf({ serial: row?.serial ?? null, eui64 });
    if (n.change === 'sync' && row && !(await this.syncMayCommit(row, code))) {
      return { changed: false, released: false };
    }
    const key = n.publicKeyHex ? Buffer.from(n.publicKeyHex, 'hex') : null;
    if (row?.publicKey && key && !Buffer.from(row.publicKey).equals(key)) {
      this.log.warn(`node ${n.eui64Hex}: the gateway admitted it with another key than registered`);
    }
    const unchanged =
      row?.claimState === 'committed' &&
      row.longRdId === n.longRdId &&
      (key === null || (row.publicKey !== null && Buffer.from(row.publicKey).equals(key)));
    const now = new Date();

    await this.db.transaction(async (tx) => {
      // The gateway's registry is the authority on its Long RD IDs.
      await tx
        .update(nodeRegistry)
        .set({ longRdId: null, updatedAt: now })
        .where(and(eq(nodeRegistry.longRdId, n.longRdId), ne(nodeRegistry.eui64, eui64)));
      const fields = {
        claimState: 'committed' as const,
        claimStateChangedAt: row?.claimState === 'committed' ? row.claimStateChangedAt : now,
        blockedReason: null,
        longRdId: n.longRdId,
        hwModel: n.hwModel || row?.hwModel || null,
        ...(key ? { publicKey: key } : {}),
        ...(n.how ? { admittedHow: n.how } : {}),
        admittedByGatewayId: gatewayId,
        ...(n.change === 'admitted' || !row?.admittedAt ? { admittedAt: now } : {}),
        updatedAt: now,
      };
      await tx
        .insert(nodeRegistry)
        .values({ eui64, ...fields })
        .onConflictDoUpdate({ target: nodeRegistry.eui64, set: fields });
      await tx
        .insert(devices)
        .values({ code, hwModel: n.hwModel || null })
        .onConflictDoUpdate({
          target: devices.code,
          set: { releasedAt: null, updatedAt: now },
        });
    });
    // After the registry, in a statement of its own: the record is no
    // parameter of the one above, whose failure is logged with them.
    await this.records.reported(gatewayCode, n, row);
    return { changed: !unchanged, released: false };
  }

  /** A sync commits a node the cloud does not have as committed only if the
   * operator did not release or block it. */
  private async syncMayCommit(row: NodeRegistryRow, code: string): Promise<boolean> {
    if (row.claimState === 'committed') return true;
    if (row.claimState !== 'unclaimed') return false;
    const [released] = await this.db
      .select({ id: devices.id })
      .from(devices)
      .where(and(eq(devices.code, code), isNotNull(devices.releasedAt)))
      .limit(1);
    return !released;
  }

  /**
   * Waits for the operator: a new row, or an unclaimed (released) one, as
   * `pending_admin` with the key it asked with. Asked again with another
   * key, an approval no longer holds — the operator approved a key, not an
   * EUI-64. A committed or blocked node stays as it is (the gateway acts
   * on the roster).
   */
  private async pending(
    n: JoinNodeUplink,
    eui64: Buffer,
    row: NodeRegistryRow | undefined,
  ): Promise<JoinNodeOutcome> {
    const key = n.publicKeyHex ? Buffer.from(n.publicKeyHex, 'hex') : null;
    if (!key) return { changed: false, released: false };
    if (row?.claimState === 'committed' || row?.claimState === 'blocked') {
      this.log.warn(`node ${n.eui64Hex} asked to join, but it is ${row.claimState} here`);
      return { changed: false, released: false };
    }
    const sameKey = row?.publicKey != null && Buffer.from(row.publicKey).equals(key);
    if (row?.claimState === 'pending_admin' && sameKey) {
      return { changed: false, released: false };
    }
    const now = new Date();
    const fields = {
      claimState: 'pending_admin' as const,
      claimStateChangedAt: now,
      adminApproved: false,
      publicKey: key,
      hwModel: n.hwModel || row?.hwModel || null,
      updatedAt: now,
    };
    await this.db
      .insert(nodeRegistry)
      .values({ eui64, ...fields })
      .onConflictDoUpdate({ target: nodeRegistry.eui64, set: fields });
    return { changed: true, released: false };
  }

  /**
   * A gateway reports a node removed there until the roster no longer lets
   * it in: the same report may come more than once, and changes nothing then.
   */
  private async removed(
    gatewayId: string,
    eui64: Buffer,
    row: NodeRegistryRow | undefined,
  ): Promise<JoinNodeOutcome> {
    if (row?.claimState !== 'committed') return this.removedUnjoined(gatewayId, eui64, row);
    // Taken out at a follower: the owner changes the keys (K2).
    await this.nodeRemoved.removed(
      row.eui64,
      `node ${deviceCodeOf(row)} removed at a gateway`,
      null,
      gatewayId,
    );
    const now = new Date();
    const code = deviceCodeOf(row);
    await this.db.transaction(async (tx) => {
      await tx
        .update(nodeRegistry)
        .set({
          claimState: 'unclaimed',
          adminApproved: false,
          longRdId: null,
          ...NO_JOIN_RECORD,
          claimStateChangedAt: now,
          updatedAt: now,
        })
        .where(eq(nodeRegistry.eui64, row.eui64));
      await tx
        .update(devices)
        .set({ releasedAt: now, updatedAt: now })
        .where(and(eq(devices.code, code), isNull(devices.releasedAt)));
    });
    return { changed: true, released: true };
  }

  /**
   * It joined and was removed while the gateway had no session: the cloud
   * has it as Known or approved, or not at all. It had the network's keys,
   * and the decision from before the removal must not let it in again; a
   * later one does. A row stays in every case: the next report finds it.
   */
  private async removedUnjoined(
    gatewayId: string,
    eui64: Buffer,
    row: NodeRegistryRow | undefined,
  ): Promise<JoinNodeOutcome> {
    if (row && !letsIn(row)) return { changed: false, released: false };
    await this.nodeRemoved.removed(
      eui64,
      `node ${deviceCodeOf({ serial: row?.serial ?? null, eui64 })} removed at a gateway`,
      null,
      gatewayId,
    );
    const now = new Date();
    const fields = {
      claimState: 'unclaimed' as const,
      claimStateChangedAt: now,
      adminApproved: false,
      admittedByGatewayId: gatewayId,
      admittedAt: row?.admittedAt ?? now,
      updatedAt: now,
    };
    await this.db
      .insert(nodeRegistry)
      .values({ eui64, ...fields })
      .onConflictDoUpdate({ target: nodeRegistry.eui64, set: fields });
    return { changed: true, released: false };
  }
}

/** The roster lets it in without asking: approved, or Known and never joined. */
function letsIn(row: NodeRegistryRow): boolean {
  if (row.claimState === 'pending_admin') return row.adminApproved;
  return row.claimState === 'unclaimed' && row.publicKey !== null && row.admittedAt === null;
}

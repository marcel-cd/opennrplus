// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable } from '@nestjs/common';
import { and, eq, sql } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.token.js';
import { nodeMgmtCommands } from '../db/schema/node-mgmt.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { reserveCloudSsn } from './cloud-ssn.js';

/** A management command that hasn't been answered yet. */
export interface OpenCommand {
  id: string;
  serial: string;
  eui64: Uint8Array;
  type: number;
  reason: string | null;
  attempts: number;
  lastSentAt: Date | null;
  /** Rounds that ended without an answer since boot; drives the back-off. */
  failedRounds: number;
}

/** Persistence seam: the DB in production, an in-memory fake in the spec. */
export interface NodeMgmtStore {
  loadOpen(): Promise<OpenCommand[]>;
  /** Insert a pending command, or return the one already pending for the serial. */
  insertPending(cmd: {
    serial: string;
    eui64: Uint8Array;
    type: number;
    reason: string | null;
    shortAddr: number | null;
    createdByUserId: string;
  }): Promise<OpenCommand>;
  pskJrc(serial: string): Promise<Uint8Array | null>;
  reserveSsn(serial: string): Promise<number>;
  markSent(id: string, at: Date): Promise<void>;
  finish(id: string, status: 'acked' | 'rejected', resultCode: number | null): Promise<void>;
}

export const NODE_MGMT_STORE = Symbol('NODE_MGMT_STORE');

@Injectable()
export class DbNodeMgmtStore implements NodeMgmtStore {
  constructor(@Inject(DB) private readonly db: Db) {}

  async loadOpen(): Promise<OpenCommand[]> {
    const rows = await this.db
      .select({
        id: nodeMgmtCommands.id,
        serial: nodeMgmtCommands.serial,
        eui64: nodeRegistry.eui64,
        type: nodeMgmtCommands.type,
        reason: nodeMgmtCommands.reason,
        attempts: nodeMgmtCommands.attempts,
        lastSentAt: nodeMgmtCommands.lastSentAt,
      })
      .from(nodeMgmtCommands)
      .innerJoin(nodeRegistry, eq(nodeRegistry.serial, nodeMgmtCommands.serial))
      .where(eq(nodeMgmtCommands.status, 'pending'));
    return rows.map((r) => ({ ...r, eui64: new Uint8Array(r.eui64), failedRounds: 0 }));
  }

  async insertPending(cmd: Parameters<NodeMgmtStore['insertPending']>[0]): Promise<OpenCommand> {
    const [inserted] = await this.db
      .insert(nodeMgmtCommands)
      .values({
        serial: cmd.serial,
        type: cmd.type,
        reason: cmd.reason,
        shortAddr: cmd.shortAddr,
        createdByUserId: cmd.createdByUserId,
      })
      .onConflictDoNothing()
      .returning();
    const row =
      inserted ??
      (
        await this.db
          .select()
          .from(nodeMgmtCommands)
          .where(
            and(eq(nodeMgmtCommands.serial, cmd.serial), eq(nodeMgmtCommands.status, 'pending')),
          )
          .limit(1)
      )[0];
    if (!row) throw new Error(`could not queue management command for ${cmd.serial}`);
    return {
      id: row.id,
      serial: row.serial,
      eui64: cmd.eui64,
      type: row.type,
      reason: row.reason,
      attempts: row.attempts,
      lastSentAt: row.lastSentAt,
      failedRounds: 0,
    };
  }

  async pskJrc(serial: string): Promise<Uint8Array | null> {
    const [row] = await this.db
      .select({ pskJrc: nodeRegistry.pskJrc })
      .from(nodeRegistry)
      .where(eq(nodeRegistry.serial, serial))
      .limit(1);
    return row?.pskJrc ? new Uint8Array(row.pskJrc) : null;
  }

  reserveSsn(serial: string): Promise<number> {
    return reserveCloudSsn(this.db, serial);
  }

  async markSent(id: string, at: Date): Promise<void> {
    await this.db
      .update(nodeMgmtCommands)
      .set({ attempts: sql`${nodeMgmtCommands.attempts} + 1`, lastSentAt: at })
      .where(eq(nodeMgmtCommands.id, id));
  }

  async finish(id: string, status: 'acked' | 'rejected', resultCode: number | null): Promise<void> {
    await this.db
      .update(nodeMgmtCommands)
      .set({ status, resultCode, completedAt: new Date() })
      .where(and(eq(nodeMgmtCommands.id, id), eq(nodeMgmtCommands.status, 'pending')));
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  Inject,
  Injectable,
  Logger,
  type OnModuleDestroy,
  type OnModuleInit,
} from '@nestjs/common';
import type { DiagUplink } from '@opennrplus/shared';
import { and, asc, count, countDistinct, eq, gt, gte, lt, lte } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { diagnostics } from '../db/schema/diagnostics.js';
import { gateways } from '../db/schema/gateways.js';
import { DiagTotals } from './diag-totals.js';

/** How long the sections are kept (the user, plan 6.2). */
export const DIAG_KEEP_DAYS = 7;
const PURGE_EVERY_MS = 60 * 60 * 1000;
const PAGE = 2000;

/** One row of the download. */
export interface DiagExportRow {
  ts: Date;
  receivedAt: Date;
  gateway: string | null;
  device: string | null;
  source: string;
  seq: number;
  section: string;
  full: boolean;
  approx: boolean;
  data: Record<string, unknown>;
}

/**
 * The diagnostics' rows (plan 6.2): one per section, a node's counters
 * added up to totals (DiagTotals); the counts of a window, the download
 * page by page, rows older than DIAG_KEEP_DAYS deleted every hour.
 */
@Injectable()
export class DiagnosticsStoreService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('Diagnostics');
  private timer: NodeJS.Timeout | null = null;
  private readonly totals = new DiagTotals();

  constructor(@Inject(DB) private readonly db: Db) {}

  onModuleInit(): void {
    this.timer = setInterval(() => void this.purge(), PURGE_EVERY_MS);
    this.timer.unref();
    void this.purge();
  }

  onModuleDestroy(): void {
    if (this.timer) clearInterval(this.timer);
  }

  /** A Report: one row per section; a node's counters as totals. */
  async store(d: DiagUplink, gatewayId: string, deviceId: string | null): Promise<void> {
    const rows = d.sections.map((s) => {
      const t =
        d.source === 'node' && deviceId
          ? this.totals.apply(deviceId, d.seq, d.full, s.section, s.data)
          : { data: s.data, approx: false };
      return {
        ts: d.ts,
        gatewayId,
        deviceId,
        source: d.source,
        seq: d.seq,
        section: s.section,
        full: d.full,
        approx: t.approx,
        data: t.data,
      };
    });
    await this.db.insert(diagnostics).values(rows);
  }

  /** Sections since `since` by source, and the nodes among them. */
  async counts(since: Date) {
    const rows = await this.db
      .select({ source: diagnostics.source, n: count() })
      .from(diagnostics)
      .where(gte(diagnostics.receivedAt, since))
      .groupBy(diagnostics.source);
    const [dev] = await this.db
      .select({ n: countDistinct(diagnostics.deviceId) })
      .from(diagnostics)
      .where(gte(diagnostics.receivedAt, since));
    const by = (s: string) => rows.find((r) => r.source === s)?.n ?? 0;
    return {
      sections: { node: by('node'), radio: by('radio'), host: by('host') },
      devices: dev?.n ?? 0,
    };
  }

  /** The rows of [from, to] in the order they came, PAGE at a time. */
  async *rows(from: Date, to: Date): AsyncGenerator<DiagExportRow[]> {
    let after = 0;
    for (;;) {
      const page = await this.db
        .select({
          id: diagnostics.id,
          ts: diagnostics.ts,
          receivedAt: diagnostics.receivedAt,
          gateway: gateways.code,
          device: devices.code,
          source: diagnostics.source,
          seq: diagnostics.seq,
          section: diagnostics.section,
          full: diagnostics.full,
          approx: diagnostics.approx,
          data: diagnostics.data,
        })
        .from(diagnostics)
        .leftJoin(gateways, eq(gateways.id, diagnostics.gatewayId))
        .leftJoin(devices, eq(devices.id, diagnostics.deviceId))
        .where(
          and(
            gt(diagnostics.id, after),
            gte(diagnostics.receivedAt, from),
            lte(diagnostics.receivedAt, to),
          ),
        )
        .orderBy(asc(diagnostics.id))
        .limit(PAGE);
      if (page.length === 0) return;
      after = page[page.length - 1]?.id ?? after;
      yield page.map(({ id: _id, ...r }) => r);
      if (page.length < PAGE) return;
    }
  }

  private async purge(): Promise<void> {
    const before = new Date(Date.now() - DIAG_KEEP_DAYS * 24 * 3600 * 1000);
    try {
      await this.db.delete(diagnostics).where(lt(diagnostics.receivedAt, before));
    } catch (err) {
      this.log.warn(`purge failed: ${(err as Error).message}`);
    }
  }
}

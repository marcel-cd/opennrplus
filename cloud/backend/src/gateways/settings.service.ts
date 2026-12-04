// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { BadRequestException, ConflictException, Inject, Injectable } from '@nestjs/common';
import {
  changeProblems,
  GatewaySettingsReport,
  type NetworkConfigChange,
  type NetworkSettingsView,
} from '@opennrplus/shared';
import { eq, isNotNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';

/**
 * What the gateways were built with (plan 4.10b, doc/stack/settings.org):
 * their settings file, the network's fixed settings and every key the
 * operator may set with the file's value, the running one and its safe
 * range — from their retained gw/settings. The cloud keeps no copy of the
 * keys: it shows these and checks the operator's changes against them.
 */
@Injectable()
export class SettingsService {
  constructor(@Inject(DB) private readonly db: Db) {}

  /** A gw/settings. */
  async apply(gatewayId: string, report: GatewaySettingsReport): Promise<void> {
    await this.db
      .update(gateways)
      .set({ settings: report, settingsAt: new Date() })
      .where(eq(gateways.id, gatewayId));
  }

  /** The network's: its gateways' reports, the first one's values. */
  async view(): Promise<NetworkSettingsView> {
    const rows = await this.db
      .select({ code: gateways.code, settings: gateways.settings, at: gateways.settingsAt })
      .from(gateways)
      .where(isNotNull(gateways.settings))
      .orderBy(gateways.sortOrder, gateways.code);
    const out: NetworkSettingsView = {
      gateways: [],
      fixed: null,
      keys: [],
      app: [],
      mismatch: [],
    };
    let first: GatewaySettingsReport | null = null;
    for (const r of rows) {
      const s = GatewaySettingsReport.safeParse(r.settings);
      if (!s.success) continue;
      out.gateways.push({
        code: r.code,
        confName: s.data.confName,
        hostConfName: s.data.hostConfName,
        reportedAt: r.at,
      });
      if (!first) {
        first = s.data;
        continue;
      }
      if (s.data.confName !== first.confName || s.data.hostConfName !== first.hostConfName) {
        out.mismatch.push(`${r.code}: another settings file`);
      } else if (JSON.stringify(s.data.fixed) !== JSON.stringify(first.fixed)) {
        out.mismatch.push(`${r.code}: other fixed settings`);
      }
    }
    if (first) {
      if (first.hostConfName !== first.confName) {
        out.mismatch.push(`${out.gateways[0]?.code}: radio and host built from different files`);
      }
      out.fixed = first.fixed;
      out.keys = first.keys;
      out.app = first.app;
    }
    return out;
  }

  /** The names of the keys the gateways know (`mac`), null before a report. */
  async keyNames(): Promise<Set<string> | null> {
    const v = await this.view();
    return v.gateways.length === 0 ? null : new Set(v.keys.map((k) => k.name));
  }

  /** The change fits the gateways' keys and safe ranges, else 400 / 409. */
  async check(change: NetworkConfigChange): Promise<void> {
    const v = await this.view();
    if (v.gateways.length === 0) {
      throw new ConflictException('no gateway has reported its settings yet');
    }
    const problems = changeProblems(v, change);
    if (problems.length > 0) throw new BadRequestException(problems.join('; '));
  }
}

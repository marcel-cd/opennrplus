// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { BadRequestException, ConflictException, Inject, Injectable } from '@nestjs/common';
import {
  changeProblems,
  GatewaySettingsReport,
  type MacConfig,
  macApply,
  macEncodedSize,
  type NetworkConfigChange,
  type NetworkSettingsView,
} from '@opennrplus/shared';
import { eq, isNotNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';

/**
 * What the gateways were built with
 * (doc/stack/settings.org): their settings file, the network's fixed
 * settings and every setting the operator may change — as whole
 * MacConfig / AppConfig messages: the file's, the running, the safe range
 * — from their retained gw/settings. The cloud keeps no copy: it shows
 * these and checks the operator's changes against them.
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
      mac: null,
      app: null,
      nodeMacConfigMax: null,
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
      out.mac = first.mac;
      out.app = first.app;
      out.nodeMacConfigMax = first.nodeMacConfigMax;
    }
    return out;
  }

  /** What the gateways' MAC configuration has (its highest values), null before a report. */
  async known(): Promise<MacConfig | null> {
    return (await this.view()).mac?.max ?? null;
  }

  /**
   * The change fits the gateways' settings and safe ranges, and the
   * resulting MacConfig (`current`, the stored one, with the change;
   * version `next`) holds no values that do not go together and fits a
   * node's update; else 400 / 409.
   */
  async check(change: NetworkConfigChange, current: MacConfig, next: number): Promise<void> {
    const v = await this.view();
    if (v.gateways.length === 0) {
      throw new ConflictException('no gateway has reported its settings yet');
    }
    const problems = changeProblems(v, change, current);
    const size = macEncodedSize(macApply(current, change.mac, change.airtime), next);
    if (v.nodeMacConfigMax != null && size > v.nodeMacConfigMax) {
      problems.push(
        `the settings changed here take ${size} octets, a node takes ${v.nodeMacConfigMax}: ` +
          'put the rest into the settings file',
      );
    }
    if (problems.length > 0) throw new BadRequestException(problems.join('; '));
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable } from '@nestjs/common';
import { AirtimeProfileReport, type AirtimeProfileView } from '@opennrplus/shared';
import { eq, isNotNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { gateways } from '../db/schema/gateways.js';

/**
 * The gateways' airtime profiles (plan 4.7, doc/architecture.org "Airtime
 * rules"): code in their radio firmware, reported in gw/status. Kept per
 * gateway; the operator sees them by name, with the gateways that run
 * each — their numbers are the network configuration's `airtime.*` keys.
 */
@Injectable()
export class AirtimeService {
  constructor(@Inject(DB) private readonly db: Db) {}

  /** A gw/status that carried them. */
  async apply(gatewayId: string, profiles: AirtimeProfileReport[]): Promise<void> {
    await this.db
      .update(gateways)
      .set({ airtimeProfiles: profiles })
      .where(eq(gateways.id, gatewayId));
  }

  /** Every profile reported, by name in the first gateway's order. */
  async profiles(): Promise<AirtimeProfileView[]> {
    const rows = await this.db
      .select({ code: gateways.code, profiles: gateways.airtimeProfiles })
      .from(gateways)
      .where(isNotNull(gateways.airtimeProfiles))
      .orderBy(gateways.sortOrder, gateways.code);
    const out = new Map<string, AirtimeProfileView>();
    for (const r of rows) {
      const list = AirtimeProfileReport.array().safeParse(r.profiles);
      if (!list.success) continue;
      for (const p of list.data) {
        const seen = out.get(p.name);
        if (seen) seen.gateways.push(r.code);
        else out.set(p.name, { ...p, gateways: [r.code] });
      }
    }
    return [...out.values()];
  }
}

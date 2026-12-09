// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { GatewayUpdateFile } from '@opennrplus/shared';
import { and, desc, eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { gatewayAudit } from '../db/schema/gateway-audit.js';
import { gateways } from '../db/schema/gateways.js';

/** Each gateway's last word on an update file it was sent (its `update_file` event, plan 7.1c). */
export async function gatewayUpdateFiles(db: Db): Promise<GatewayUpdateFile[]> {
  const gws = await db
    .select({ id: gateways.id, code: gateways.code, name: gateways.name })
    .from(gateways);
  const out: GatewayUpdateFile[] = [];
  for (const g of gws) {
    const [e] = await db
      .select({ detail: gatewayAudit.detail, at: gatewayAudit.ts })
      .from(gatewayAudit)
      .where(and(eq(gatewayAudit.gatewayId, g.id), eq(gatewayAudit.event, 'update_file')))
      .orderBy(desc(gatewayAudit.ts))
      .limit(1);
    const d = (e?.detail ?? {}) as { imageId?: number; stored?: boolean; reason?: string };
    out.push({
      gatewayId: g.id,
      code: g.code,
      name: g.name,
      imageId: typeof d.imageId === 'number' && d.imageId !== 0 ? d.imageId : null,
      stored: typeof d.stored === 'boolean' ? d.stored : null,
      reason: d.reason || null,
      at: e?.at ?? null,
    });
  }
  return out;
}

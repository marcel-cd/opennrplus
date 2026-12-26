// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The gateways that said hello and wait to be added (rule G1): a row
 * per key, kept while it says hello, and the list the operator sees with
 * the network each one runs (J3).
 */

import type { Logger } from '@nestjs/common';
import type { FoundGateway } from '@opennrplus/shared';
import { and, eq, gt, lt } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { type GatewayRequestRow, gatewayRequests } from '../db/schema/gateway-adding.js';
import type { HelloInput } from './adding.hello.js';
import { addRole } from './adding.network.js';
import { IGNORE_MS, REQUEST_FRESH_MS, shortFingerprint } from './adding.rules.js';

const PENDING_MAX = 20; // gateways waiting at a time: more is not a LAN, it is a flood

/** The request's row, new or seen again; null when too many wait. */
export async function upsertRequest(
  db: Db,
  log: Logger,
  req: GatewayRequestRow | undefined,
  fingerprint: string,
  input: HelloInput,
): Promise<GatewayRequestRow | null> {
  const now = new Date();
  const seen = {
    csrDer: Buffer.from(input.csrDer),
    hwModel: input.hwModel || null,
    firmware: input.firmware || null,
    remoteIp: input.remoteIp ?? null,
    cloudAddress: input.cloudAddress,
    networkId: input.networkId,
    networkNodes: input.networkNodes,
    lastSeenAt: now,
  };
  if (req) {
    // Ignored a day ago, added to a gateway that is gone, or a replaced
    // board with a network of its own now (a hello with the network the
    // new board took is answered before): found anew.
    const again =
      (req.state === 'ignored' && now.getTime() - (req.decidedAt?.getTime() ?? 0) > IGNORE_MS) ||
      (req.state === 'added' && !req.gatewayId) ||
      req.state === 'replaced';
    const anew = { state: 'pending', decidedAt: null, firstSeenAt: now, replacedNetworkId: null };
    const [row] = await db
      .update(gatewayRequests)
      .set({ ...seen, ...(again ? anew : {}) })
      .where(eq(gatewayRequests.id, req.id))
      .returning();
    return row ?? null;
  }
  // Those that stopped saying hello a day ago are gone: their rows too.
  await db
    .delete(gatewayRequests)
    .where(
      and(
        eq(gatewayRequests.state, 'pending'),
        lt(gatewayRequests.lastSeenAt, new Date(now.getTime() - IGNORE_MS)),
      ),
    );
  const waiting = await db
    .select({ id: gatewayRequests.id })
    .from(gatewayRequests)
    .where(
      and(
        eq(gatewayRequests.state, 'pending'),
        gt(gatewayRequests.lastSeenAt, new Date(now.getTime() - REQUEST_FRESH_MS)),
      ),
    );
  if (waiting.length >= PENDING_MAX) {
    log.warn(`hello from ${input.remoteIp}: ${PENDING_MAX} gateways wait already — refused`);
    return null;
  }
  const [row] = await db
    .insert(gatewayRequests)
    .values({ fingerprint, ...seen })
    .returning();
  log.log(`a gateway said hello: ${shortFingerprint(fingerprint)} from ${input.remoteIp}`);
  return row ?? null;
}

/**
 * The gateways that wait to be added and still say hello, each with the
 * network it runs and what it would become as a new gateway (J3).
 */
export async function foundRequests(db: Db, ownerId: string | null): Promise<FoundGateway[]> {
  const rows = await db
    .select()
    .from(gatewayRequests)
    .where(
      and(
        eq(gatewayRequests.state, 'pending'),
        gt(gatewayRequests.lastSeenAt, new Date(Date.now() - REQUEST_FRESH_MS)),
      ),
    );
  return rows.map((r) => {
    const role = addRole(ownerId, null, r.networkNodes ?? 0);
    return {
      id: r.id,
      fingerprint: shortFingerprint(r.fingerprint),
      hwModel: r.hwModel,
      firmware: r.firmware,
      remoteIp: r.remoteIp,
      firstSeenAt: r.firstSeenAt,
      lastSeenAt: r.lastSeenAt,
      networkId: r.networkId,
      networkNodes: r.networkNodes,
      addsAs: role === 'restore' ? 'follower' : role,
    };
  });
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Adding a gateway without a factory registration (rule G1, plan 2.7).
 *
 * A gateway without a certificate says hello — to the cloud it found in
 * its LAN, or to the one a pairing code names — and repeats it every few
 * seconds. Here: the hello, the gateways found, the operator's Add (as a
 * new gateway or as the new board of an existing one) and Ignore, and
 * the pairing codes. The rules without a database: adding.rules.ts.
 */

import {
  BadRequestException,
  ConflictException,
  Inject,
  Injectable,
  Logger,
  NotFoundException,
} from '@nestjs/common';
import type { AddGatewayInput, FoundGateway } from '@opennrplus/shared';
import { and, eq, gt, lt } from 'drizzle-orm';
import { hasPgCode } from '../common/pg-error.js';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type GatewayRequestRow, gatewayRequests } from '../db/schema/gateway-adding.js';
import { type GatewayRow, gateways } from '../db/schema/gateways.js';
import { clearRecordHolder } from '../nodes/join-record.holder.js';
import { added, type HelloInput, type HelloResult } from './adding.hello.js';
import {
  IGNORE_MS,
  isLanAddress,
  lanAddressOf,
  nextGatewayCode,
  REQUEST_FRESH_MS,
  shortFingerprint,
} from './adding.rules.js';
import { GatewayAuditService } from './audit.service.js';
import { CertRenewalService } from './cert-renewal.service.js';
import { GatewaysService } from './gateways.service.js';
import { PairingCodesService } from './pairing-codes.service.js';
import { PkiService } from './pki.service.js';
import { RevocationService } from './revocation.service.js';

const PENDING_MAX = 20; // gateways waiting at a time: more is not a LAN, it is a flood

@Injectable()
export class GatewayAddingService {
  private readonly log = new Logger('GatewayAdding');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(PkiService) private readonly pki: PkiService,
    @Inject(GatewaysService) private readonly gws: GatewaysService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(PairingCodesService) private readonly codes: PairingCodesService,
    @Inject(RevocationService) private readonly revocations: RevocationService,
    @Inject(CertRenewalService) private readonly renewal: CertRenewalService,
  ) {}

  async hello(input: HelloInput): Promise<HelloResult> {
    let fingerprint: string;
    try {
      fingerprint = await this.pki.keyFingerprint(input.csrDer);
    } catch (err) {
      throw new BadRequestException(`hello: ${(err as Error).message}`);
    }
    const [req] = await this.db
      .select()
      .from(gatewayRequests)
      .where(eq(gatewayRequests.fingerprint, fingerprint))
      .limit(1);

    // Added before: its certificate again (a public thing; the answer may
    // have been lost on the way), a new one when that is about to end.
    if (req?.state === 'added' && req.gatewayId) {
      const [gw] = await this.db.select().from(gateways).where(eq(gateways.id, req.gatewayId));
      const again = added(gw && (await this.renewal.current(gw, input.csrDer, fingerprint)));
      if (gw && again) await this.heardAt(gw, lanAddressOf(input.remoteIp, input.direct));
      if (again) return again;
    }

    if (input.pairingCode !== '') {
      // The code first: a wrong one leaves no trace among the found.
      const pc = await this.codes.take(input.pairingCode, fingerprint);
      const row = pc ? await this.upsert(req, fingerprint, input) : null;
      if (!pc || !row) return { state: 'refused' };
      const gw = await this.make(
        row,
        {
          code: (pc.code as AddGatewayInput['code']) ?? undefined,
          name: pc.name ?? undefined,
          replacesId: pc.replacesId ?? undefined,
        },
        pc.createdBy ?? 'pairing-code',
      );
      await this.heardAt(gw, lanAddressOf(input.remoteIp, input.direct));
      return added(gw) ?? { state: 'refused' };
    }

    if (!env.GATEWAY_LAN_ADDING || !input.direct || !isLanAddress(input.remoteIp)) {
      return { state: 'refused' };
    }
    return (await this.upsert(req, fingerprint, input))
      ? { state: 'pending' }
      : { state: 'refused' };
  }

  /** The request's row, new or seen again; null when too many wait. */
  private async upsert(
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
      lastSeenAt: now,
    };
    if (req) {
      // Ignored a day ago, or added to a gateway that is gone: found anew.
      const again =
        (req.state === 'ignored' && now.getTime() - (req.decidedAt?.getTime() ?? 0) > IGNORE_MS) ||
        (req.state === 'added' && !req.gatewayId);
      const [row] = await this.db
        .update(gatewayRequests)
        .set({ ...seen, ...(again ? { state: 'pending', decidedAt: null, firstSeenAt: now } : {}) })
        .where(eq(gatewayRequests.id, req.id))
        .returning();
      return row ?? null;
    }
    // Those that stopped saying hello a day ago are gone: their rows too.
    await this.db
      .delete(gatewayRequests)
      .where(
        and(
          eq(gatewayRequests.state, 'pending'),
          lt(gatewayRequests.lastSeenAt, new Date(now.getTime() - IGNORE_MS)),
        ),
      );
    const waiting = await this.db
      .select({ id: gatewayRequests.id })
      .from(gatewayRequests)
      .where(
        and(
          eq(gatewayRequests.state, 'pending'),
          gt(gatewayRequests.lastSeenAt, new Date(now.getTime() - REQUEST_FRESH_MS)),
        ),
      );
    if (waiting.length >= PENDING_MAX) {
      this.log.warn(`hello from ${input.remoteIp}: ${PENDING_MAX} gateways wait already — refused`);
      return null;
    }
    const [row] = await this.db
      .insert(gatewayRequests)
      .values({ fingerprint, ...seen })
      .returning();
    this.log.log(`a gateway said hello: ${shortFingerprint(fingerprint)} from ${input.remoteIp}`);
    return row ?? null;
  }

  /** The gateways that wait to be added and still say hello. */
  async found(): Promise<FoundGateway[]> {
    const rows = await this.db
      .select()
      .from(gatewayRequests)
      .where(
        and(
          eq(gatewayRequests.state, 'pending'),
          gt(gatewayRequests.lastSeenAt, new Date(Date.now() - REQUEST_FRESH_MS)),
        ),
      );
    return rows.map((r) => ({
      id: r.id,
      fingerprint: shortFingerprint(r.fingerprint),
      hwModel: r.hwModel,
      firmware: r.firmware,
      remoteIp: r.remoteIp,
      firstSeenAt: r.firstSeenAt,
      lastSeenAt: r.lastSeenAt,
    }));
  }

  async add(requestId: string, input: AddGatewayInput, actorUserId: string): Promise<GatewayRow> {
    const [req] = await this.db
      .select()
      .from(gatewayRequests)
      .where(and(eq(gatewayRequests.id, requestId), eq(gatewayRequests.state, 'pending')));
    if (!req) throw new NotFoundException('that gateway no longer waits to be added');
    const gw = await this.make(req, input, actorUserId);
    // A gateway waits here only after a hello straight from the LAN.
    return this.heardAt(gw, lanAddressOf(req.remoteIp, true));
  }

  /** Where the gateway is in the cloud's network (its setup page is there); kept when it changed. */
  private async heardAt(gw: GatewayRow, address: string | null): Promise<GatewayRow> {
    if (gw.lanAddress === address) return gw;
    const [row] = await this.db
      .update(gateways)
      .set({ lanAddress: address })
      .where(eq(gateways.id, gw.id))
      .returning();
    if (row) this.gws.announce(row);
    return row ?? gw;
  }

  async ignore(requestId: string): Promise<void> {
    const [row] = await this.db
      .update(gatewayRequests)
      .set({ state: 'ignored', decidedAt: new Date() })
      .where(and(eq(gatewayRequests.id, requestId), eq(gatewayRequests.state, 'pending')))
      .returning({ id: gatewayRequests.id });
    if (!row) throw new NotFoundException('that gateway no longer waits to be added');
  }

  /** The request becomes a gateway: a new one, or the new board of one. */
  private async make(
    req: GatewayRequestRow,
    input: AddGatewayInput,
    actorUserId: string,
  ): Promise<GatewayRow> {
    const now = new Date();
    const old = input.replacesId ? await this.gws.get(input.replacesId) : null;
    const code =
      old?.code ??
      input.code ??
      nextGatewayCode(
        (await this.db.select({ code: gateways.code }).from(gateways)).map((g) => g.code),
      );
    const cert = await this.pki.signAs(code, new Uint8Array(req.csrDer));
    const issued = {
      keyFingerprint: shortFingerprint(req.fingerprint),
      status: 'active',
      enrolledAt: now,
      certPem: cert.certPem,
      certSerial: cert.serial,
      certFingerprint: cert.fingerprint,
      certExpiresAt: cert.validUntil,
      updatedAt: now,
    };
    let row: GatewayRow | undefined;
    if (old) {
      await this.revocations.revoke(old, 'replaced'); // the old board is out
      await clearRecordHolder(this.db, old.code); // the new one asks for its nodes' join records
      // ... and its hello, should it still run, is not answered with the
      // new board's certificate: hidden for a day, then found like any other.
      await this.db
        .update(gatewayRequests)
        .set({ state: 'ignored', gatewayId: null, decidedAt: now })
        .where(eq(gatewayRequests.gatewayId, old.id));
      [row] = await this.db
        .update(gateways)
        .set({ ...issued, hwModel: req.hwModel ?? old.hwModel })
        .where(eq(gateways.id, old.id))
        .returning();
    } else {
      try {
        [row] = await this.db
          .insert(gateways)
          .values({
            code,
            name: input.name ?? null,
            hwModel: req.hwModel,
            addedAt: now,
            ...issued,
          })
          .returning();
      } catch (err) {
        if (hasPgCode(err, '23505'))
          throw new ConflictException(`a gateway ${code} exists already`);
        throw err;
      }
    }
    if (!row) throw new Error('adding the gateway returned no row');
    await this.db
      .update(gatewayRequests)
      .set({ state: 'added', gatewayId: row.id, decidedAt: now })
      .where(eq(gatewayRequests.id, req.id));
    await this.audit.record({
      gatewayId: row.id,
      event: old ? 'replaced' : 'added',
      certFp: cert.fingerprint,
      detail: {
        code,
        key: shortFingerprint(req.fingerprint),
        from: req.remoteIp,
        actorUserId,
        ...(old ? { oldCertFp: old.certFingerprint } : {}),
      },
    });
    this.gws.announce(row);
    await this.gws.bring(row.id);
    this.log.log(`${old ? 'replaced' : 'added'} ${code}: key ${shortFingerprint(req.fingerprint)}`);
    return row;
  }
}

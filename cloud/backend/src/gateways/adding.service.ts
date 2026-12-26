// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Adding a gateway without a factory registration (rule G1).
 *
 * A gateway without a certificate says hello — to the cloud it found in
 * its LAN, or to the one a pairing code names — and repeats it every few
 * seconds. Here: the hello, the gateways found, the operator's Add (as a
 * new gateway or as the new board of an existing one) and Ignore, and
 * the pairing codes. What it becomes in the network (J3): the first one
 * runs it, the others follow, a new board of that one takes it over; the
 * board it replaced is told so when it says hello with that network. The
 * rules without a database: adding.rules.ts, adding.network.ts,
 * adding.replaced.ts.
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
import { and, eq } from 'drizzle-orm';
import { hasPgCode } from '../common/pg-error.js';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type GatewayRequestRow, gatewayRequests } from '../db/schema/gateway-adding.js';
import { type GatewayRow, gateways } from '../db/schema/gateways.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { clearRecordHolder } from '../nodes/join-record.holder.js';
import { added, type HelloInput, type HelloResult } from './adding.hello.js';
import { addRole, notAddedBecause } from './adding.network.js';
import { type Place, placeOf, waitsAgain } from './adding.place.js';
import { isReplacedHello, networkTaken, REPLACED_NONCE_LEN } from './adding.replaced.js';
import { foundRequests, upsertRequest } from './adding.requests.js';
import { isLanAddress, nextGatewayCode, shortFingerprint } from './adding.rules.js';
import { GatewayAuditService } from './audit.service.js';
import { CertRenewalService } from './cert-renewal.service.js';
import { GatewaysService } from './gateways.service.js';
import { NetworkService } from './network.service.js';
import { PairingCodesService } from './pairing-codes.service.js';
import { PkiService } from './pki.service.js';
import { RevocationService } from './revocation.service.js';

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
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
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
      if (gw && again) await this.heardAt(gw, placeOf(input), waitsAgain(gw, input));
      if (again) return again;
    }

    // A new board took its place and this network: told so, with the CA's
    // proof over the hello's nonce, whatever else the hello carries; a
    // hello without one (a firmware from before) cannot check a proof and
    // waits. With another network it is found again like any other (below).
    if (isReplacedHello(req, input.networkId)) {
      if (input.nonce.length !== REPLACED_NONCE_LEN) return { state: 'pending' };
      return {
        state: 'replaced',
        proof: await this.pki.replacedProof(fingerprint, input.networkId, input.nonce),
      };
    }

    if (input.pairingCode !== '') {
      // One that would not be added keeps the code for after its nodes are gone.
      if (addRole(await this.ownerId(), null, input.networkNodes) == null) {
        this.log.warn(`hello with a pairing code refused: ${notAddedBecause(input.networkNodes)}`);
        return { state: 'refused' };
      }
      // The code first: a wrong one leaves no trace among the found.
      const pc = await this.codes.take(input.pairingCode, fingerprint);
      const row = pc ? await upsertRequest(this.db, this.log, req, fingerprint, input) : null;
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
      await this.heardAt(gw, placeOf(input));
      return added(gw) ?? { state: 'refused' };
    }

    if (!env.GATEWAY_LAN_ADDING || !input.direct || !isLanAddress(input.remoteIp)) {
      return { state: 'refused' };
    }
    return (await upsertRequest(this.db, this.log, req, fingerprint, input))
      ? { state: 'pending' }
      : { state: 'refused' };
  }

  /** The gateways that wait to be added and still say hello. */
  async found(): Promise<FoundGateway[]> {
    return foundRequests(this.db, await this.ownerId());
  }

  async add(requestId: string, input: AddGatewayInput, actorUserId: string): Promise<GatewayRow> {
    const [req] = await this.db
      .select()
      .from(gatewayRequests)
      .where(and(eq(gatewayRequests.id, requestId), eq(gatewayRequests.state, 'pending')));
    if (!req) throw new NotFoundException('that gateway no longer waits to be added');
    // One with nodes of its own waits for a yes at the gateway; a pairing
    // code, typed at the gateway, is that yes.
    const gw = await this.make(req, input, actorUserId, req.networkNodes || null);
    // A gateway waits here only after a hello straight from the LAN.
    return this.heardAt(gw, placeOf({ ...req, direct: true }));
  }

  /**
   * Where the gateway is in the cloud's network (its setup page is there), and with how many
   * nodes it waits for a yes at the gateway; kept when one of them changed.
   */
  private async heardAt(
    gw: GatewayRow,
    place: Place,
    waitsWithNodes = gw.waitsWithNodes,
  ): Promise<GatewayRow> {
    if (
      gw.lanAddress === place.lanAddress &&
      gw.cloudAddress === place.cloudAddress &&
      gw.waitsWithNodes === waitsWithNodes
    )
      return gw;
    const [row] = await this.db
      .update(gateways)
      .set({ ...place, waitsWithNodes })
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
    waitsWithNodes: number | null = null,
  ): Promise<GatewayRow> {
    const now = new Date();
    const old = input.replacesId ? await this.gws.get(input.replacesId) : null;
    const net = await this.network.ensureRow();
    // Before anything changes: one that is not added leaves no trace.
    const role = addRole(net.ownerGatewayId, old?.id ?? null, req.networkNodes ?? 0);
    if (!role) throw new ConflictException(notAddedBecause(req.networkNodes ?? 0));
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
      waitsWithNodes,
      updatedAt: now,
    };
    let row: GatewayRow | undefined;
    if (old) {
      await this.revocations.revoke(old, 'replaced'); // the old board is out
      await clearRecordHolder(this.db, old.code); // the new one asks for its nodes' join records
      // ... and its hello, should it still run, is not answered with the
      // new board's certificate: while it names the network the new board
      // takes, it is told so and drops it (adding.replaced.ts).
      await this.db
        .update(gatewayRequests)
        .set({
          state: 'replaced',
          gatewayId: null,
          decidedAt: now,
          replacedNetworkId: networkTaken(role, req.networkId, net.networkId),
        })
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
    if (role === 'owner') await this.network.takeOwner(row.id);
    if (role === 'restore') {
      await this.network.restoreTo(row.id);
      // The old board's retained NetworkState shows the Network ID the new
      // one is to restore: gone, so only the new board's own counts.
      this.publisher.clearNetworkState(code);
    }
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
        role,
        ...(old ? { oldCertFp: old.certFingerprint } : {}),
      },
    });
    this.gws.announce(row);
    await this.gws.bring(row.id);
    this.log.log(
      `${old ? 'replaced' : 'added'} ${code} as ${role}: key ${shortFingerprint(req.fingerprint)}`,
    );
    return row;
  }

  private async ownerId(): Promise<string | null> {
    return (await this.network.ensureRow()).ownerGatewayId;
  }
}

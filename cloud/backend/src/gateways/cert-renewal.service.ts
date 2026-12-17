// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import { and, eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type GatewayRow, gateways } from '../db/schema/gateways.js';
import { certDue, shortFingerprint } from './adding.rules.js';
import { GatewayAuditService } from './audit.service.js';
import { GatewaysService } from './gateways.service.js';
import { PkiService } from './pki.service.js';
import { RevocationService } from './revocation.service.js';

/**
 * A gateway's certificate lasts a year; nobody has to remember that. An
 * added gateway that says hello while its certificate is about to end
 * (adding.rules.ts: `certDue`) gets a new one for the same code, from the
 * request of that hello — the same key, shown again. The old certificate
 * is revoked. Audited as `cert_renewed`.
 */
@Injectable()
export class CertRenewalService {
  private readonly log = new Logger('CertRenewal');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(PkiService) private readonly pki: PkiService,
    @Inject(RevocationService) private readonly revocations: RevocationService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(GatewaysService) private readonly gws: GatewaysService,
  ) {}

  /**
   * The gateway's row with the certificate its hello is answered with: the
   * one it has, or a new one when that is due. `keyFingerprint`: of the
   * request's key, the one the gateway was added with.
   */
  async current(gw: GatewayRow, csrDer: Uint8Array, keyFingerprint: string): Promise<GatewayRow> {
    const now = new Date();
    if (!gw.certSerial || !gw.certExpiresAt || !certDue(gw.certExpiresAt, now)) return gw;
    const cert = await this.pki.signAs(gw.code, csrDer);
    const [row] = await this.db
      .update(gateways)
      .set({
        certPem: cert.certPem,
        certSerial: cert.serial,
        certFingerprint: cert.fingerprint,
        certExpiresAt: cert.validUntil,
        enrolledAt: now,
        updatedAt: now,
      })
      .where(and(eq(gateways.id, gw.id), eq(gateways.certSerial, gw.certSerial)))
      .returning();
    if (!row) {
      // Another hello of it renewed meanwhile: that certificate is the
      // one; this one never left the cloud.
      const [other] = await this.db.select().from(gateways).where(eq(gateways.id, gw.id));
      return other ?? gw;
    }
    await this.revocations.revoke(gw, 'renewed');
    await this.audit.record({
      gatewayId: gw.id,
      event: 'cert_renewed',
      certFp: cert.fingerprint,
      detail: {
        code: gw.code,
        key: shortFingerprint(keyFingerprint),
        oldCertFp: gw.certFingerprint,
        validUntil: cert.validUntil.toISOString(),
      },
    });
    this.gws.announce(row);
    this.log.log(`renewed the certificate of ${gw.code}: key ${shortFingerprint(keyFingerprint)}`);
    return row;
  }
}

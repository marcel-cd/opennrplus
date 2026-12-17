// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { chmod, rename, writeFile } from 'node:fs/promises';
import { resolve } from 'node:path';
import {
  Inject,
  Injectable,
  Logger,
  type OnApplicationBootstrap,
  type OnModuleDestroy,
} from '@nestjs/common';
import { asc, lt } from 'drizzle-orm';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import type { GatewayRow } from '../db/schema/gateways.js';
import { type RevocationReason, revokedCertificates } from '../db/schema/revoked-certificates.js';
import { GatewayAuditService } from './audit.service.js';
import { BrokerSessionService } from './broker-session.service.js';
import { PkiService } from './pki.service.js';

const DAY_MS = 24 * 60 * 60 * 1000;

/** What of a gateway's row names its certificate. */
export type CertificateOf = Pick<
  GatewayRow,
  'id' | 'code' | 'certSerial' | 'certFingerprint' | 'certExpiresAt'
>;

/**
 * Gateway certificates that are out before their time: a gateway was
 * removed, its board replaced, its certificate renewed. The rows are the
 * record; from them the certificate revocation list is signed and written
 * where the broker reads it (`MQTT_CRL_PATH`), at every revocation, at
 * every start and daily — the list's nextUpdate moves on, the broker
 * never meets a list that has run out.
 */
@Injectable()
export class RevocationService implements OnApplicationBootstrap, OnModuleDestroy {
  private readonly log = new Logger('Revocation');
  private timer: NodeJS.Timeout | null = null;
  private pem: string | null = null;
  // One list is built and written at a time, so the later one wins.
  private last: Promise<unknown> = Promise.resolve();
  private warned = false;

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(PkiService) private readonly pki: PkiService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(BrokerSessionService) private readonly sessions: BrokerSessionService,
  ) {}

  // After every module's init: the CA is loaded by then.
  async onApplicationBootstrap(): Promise<void> {
    await this.refresh();
    this.timer = setInterval(() => void this.refresh(), DAY_MS);
    this.timer.unref?.();
  }

  onModuleDestroy(): void {
    if (this.timer) clearInterval(this.timer);
    this.timer = null;
  }

  /**
   * The certificate in a gateway's row is out: on the list, the list at
   * the broker, the gateway's session there ended. Audited as `revoked`.
   * Nothing for a row without a certificate.
   */
  async revoke(gw: CertificateOf, reason: RevocationReason): Promise<void> {
    if (!gw.certSerial) return;
    await this.db
      .insert(revokedCertificates)
      .values({
        serial: gw.certSerial,
        gatewayCode: gw.code,
        reason,
        // A certificate lasts a year: no date, then no longer than that.
        expiresAt: gw.certExpiresAt ?? new Date(Date.now() + 365 * DAY_MS),
      })
      .onConflictDoNothing();
    await this.audit.record({
      gatewayId: gw.id,
      event: 'revoked',
      certFp: gw.certFingerprint,
      detail: { code: gw.code, reason, serial: gw.certSerial },
    });
    this.log.log(`revoked the certificate of ${gw.code} (${reason}): serial=${gw.certSerial}`);
    try {
      await this.rewrite();
    } catch (err) {
      // The row stands; the next rewrite carries it.
      this.log.error(`revocation list not rewritten: ${(err as Error).message}`);
    }
    this.sessions.end(gw.code);
  }

  /** The list as last signed; for a broker that cannot read the file. */
  async crlPem(): Promise<string> {
    return this.pem ?? this.rewrite();
  }

  /**
   * Certificates that have expired leave the list (the broker refuses
   * them by their date), and the list is signed anew.
   */
  private async refresh(): Promise<void> {
    try {
      await this.db
        .delete(revokedCertificates)
        .where(lt(revokedCertificates.expiresAt, new Date()));
      await this.rewrite();
    } catch (err) {
      this.log.error(`revocation list not refreshed: ${(err as Error).message}`);
    }
  }

  private rewrite(): Promise<string> {
    const next = this.last.then(() => this.build());
    this.last = next.catch(() => undefined);
    return next;
  }

  private async build(): Promise<string> {
    const rows = await this.db
      .select()
      .from(revokedCertificates)
      .orderBy(asc(revokedCertificates.revokedAt));
    const pem = await this.pki.crlPem(rows);
    this.pem = pem;
    await this.toFile(pem, rows.length);
    return pem;
  }

  /** Beside the file first, then renamed: the broker never reads half a list. */
  private async toFile(pem: string, count: number): Promise<void> {
    const path = resolve(env.MQTT_CRL_PATH);
    const tmp = `${path}.${process.pid}.tmp`;
    try {
      await writeFile(tmp, pem);
      // The broker reads it as another user; the list is public.
      await chmod(tmp, 0o644);
      await rename(tmp, path);
      this.log.log(`revocation list written to ${path}: ${count} certificate(s)`);
    } catch (err) {
      if (this.warned) return;
      this.warned = true;
      this.log.warn(
        `revocation list not written to ${path} (${(err as Error).message}); ` +
          'a broker elsewhere fetches GET /api/gateways/crl.pem',
      );
    }
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { pgTable, text, timestamp } from 'drizzle-orm/pg-core';

/** Why a gateway's certificate is out before its time. */
export type RevocationReason = 'released' | 'replaced' | 'renewed';

/**
 * Gateway certificates that are out before they expired: the certificate
 * revocation list the broker checks is made of these rows. Not tied to
 * the gateway's row — a released gateway has none any more. A row is
 * dropped once its certificate has expired (the broker refuses that one
 * by its date).
 */
export const revokedCertificates = pgTable('revoked_certificates', {
  // The serial as the certificate has it, hex.
  serial: text('serial').primaryKey(),
  gatewayCode: text('gateway_code').notNull(),
  reason: text('reason').$type<RevocationReason>().notNull(),
  revokedAt: timestamp('revoked_at', { withTimezone: true }).notNull().defaultNow(),
  // The certificate's notAfter.
  expiresAt: timestamp('expires_at', { withTimezone: true }).notNull(),
});

export type RevokedCertificateRow = typeof revokedCertificates.$inferSelect;

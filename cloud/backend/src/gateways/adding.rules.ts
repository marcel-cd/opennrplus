// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Adding a gateway (rule G1): the rules without a database —
 * who may say hello without a pairing code, how a fingerprint and a
 * pairing code read, which name a new gateway gets, when its certificate
 * is renewed.
 */

import { createHash, randomInt } from 'node:crypto';

/** A hello without a pairing code counts only from the cloud's own LAN. */
export function isLanAddress(ip: string | undefined): boolean {
  if (!ip) return false;
  const a = ip.replace(/^::ffff:/i, '').toLowerCase();
  if (a.startsWith('fe80:') || /^f[cd][0-9a-f]{2}:/.test(a)) return true;
  const m = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(a);
  if (!m) return false;
  const [b0, b1] = [Number(m[1]), Number(m[2])];
  return (
    b0 === 10 ||
    (b0 === 172 && b1 >= 16 && b1 <= 31) ||
    (b0 === 192 && b1 === 168) ||
    (b0 === 169 && b1 === 254)
  );
}

/** A gateway's address in the cloud's own network: of a hello that came straight from there. */
export function lanAddressOf(remoteIp: string | undefined | null, direct: boolean): string | null {
  return direct && remoteIp && isLanAddress(remoteIp) ? remoteIp.replace(/^::ffff:/i, '') : null;
}

/**
 * This cloud's address as a gateway in its LAN sees it, `192.168.1.10:3000`: the connection's
 * own end. Not the request's Host header: that is whatever the sender writes.
 */
export function ownAddress(ip: string | undefined, port: number | undefined): string | null {
  const a = lanAddressOf(ip, true);
  if (!a || !port) return null;
  return a.includes(':') ? `[${a}]:${port}` : `${a}:${port}`;
}

/** A request a proxy passed on says so in one of these headers. */
export function cameDirect(headers: Record<string, unknown>): boolean {
  return !('x-forwarded-for' in headers || 'forwarded' in headers || 'x-real-ip' in headers);
}

/** An address only the cloud's own host can use. */
export function isLocalUrl(url: string): boolean {
  try {
    const h = new URL(url).hostname;
    return h === 'localhost' || h === '[::1]' || h.startsWith('127.');
  } catch {
    return true;
  }
}

/** What the operator compares with the gateway's own: `3F9A-2C71-88B0-E4D2`. */
export function shortFingerprint(hex: string): string {
  return (hex.slice(0, 16).toUpperCase().match(/.{4}/g) ?? []).join('-');
}

// Without 0/O/1/I/L: read aloud and typed on a phone.
const ALPHABET = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789';
export const PAIRING_CODE_MINUTES = 15;

/** `K7QP-M2XD`: 8 characters of 31, about 40 bits for 15 minutes. */
export function newPairingCode(): string {
  let s = '';
  for (let i = 0; i < 8; i++) s += ALPHABET[randomInt(ALPHABET.length)];
  return `${s.slice(0, 4)}-${s.slice(4)}`;
}

/** As typed: case, blanks and the dash do not matter. */
export function normalisePairingCode(typed: string): string {
  return typed.toUpperCase().replace(/[^A-Z0-9]/g, '');
}

export function hashPairingCode(typed: string): string {
  return createHash('sha256').update(normalisePairingCode(typed), 'utf8').digest('hex');
}

/** The first free `GW-01`, `GW-02`, … among the codes in use. */
export function nextGatewayCode(inUse: readonly string[]): string {
  const taken = new Set(inUse.map((c) => c.toUpperCase()));
  for (let n = 1; n < 1000; n++) {
    const code = `GW-${String(n).padStart(2, '0')}`;
    if (!taken.has(code)) return code;
  }
  throw new Error('no free gateway code');
}

/** A request not repeated for this long is no longer "found" (the gateway is gone). */
export const REQUEST_FRESH_MS = 60_000;
/** An ignored one stays hidden this long. */
export const IGNORE_MS = 24 * 60 * 60 * 1000;

const DAY_MS = 24 * 60 * 60 * 1000;
/** A certificate lasts 365 days; with fewer days than this left it is renewed. */
export const CERT_RENEW_DAYS = 60;

/**
 * Whether a certificate that ends at `expiresAt` is renewed at the
 * gateway's hello: less than 60 days left, an expired one too.
 */
export function certDue(expiresAt: Date, now: Date): boolean {
  return expiresAt.getTime() - now.getTime() < CERT_RENEW_DAYS * DAY_MS;
}

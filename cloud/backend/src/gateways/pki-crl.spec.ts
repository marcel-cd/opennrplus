// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// First: @peculiar/x509 needs the reflect polyfill when it loads.
import 'reflect-metadata';
import { webcrypto } from 'node:crypto';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import * as x509 from '@peculiar/x509';
import { afterAll, beforeAll, describe, expect, it } from 'vitest';

const DAY_MS = 24 * 60 * 60 * 1000;
const ALG = { name: 'ECDSA', namedCurve: 'P-256', hash: 'SHA-256' };

let dir: string;
let ca: x509.X509Certificate;
let pki: import('./pki.service.js').PkiService;

// An issuing CA of the test's own, in files as make-dev-ca.sh leaves them.
// `PkiService` imports `config/env.ts`: the paths are set before it loads.
beforeAll(async () => {
  x509.cryptoProvider.set(webcrypto as unknown as webcrypto.Crypto);
  const keys = await webcrypto.subtle.generateKey(ALG, true, ['sign', 'verify']);
  ca = await x509.X509CertificateGenerator.createSelfSigned({
    name: 'CN=Test IoT Issuing CA',
    keys,
    signingAlgorithm: ALG,
    notBefore: new Date(Date.now() - DAY_MS),
    notAfter: new Date(Date.now() + DAY_MS),
    extensions: [
      new x509.BasicConstraintsExtension(true, 0, true),
      new x509.KeyUsagesExtension(
        x509.KeyUsageFlags.keyCertSign | x509.KeyUsageFlags.cRLSign,
        true,
      ),
    ],
  });
  const key = await webcrypto.subtle.exportKey('pkcs8', keys.privateKey);
  dir = mkdtempSync(join(tmpdir(), 'onrp-pki-'));
  writeFileSync(join(dir, 'iot.pem'), ca.toString('pem'));
  writeFileSync(join(dir, 'iot-key.pem'), x509.PemConverter.encode(key, 'PRIVATE KEY'));
  process.env.IOT_CA_CERT_PATH = join(dir, 'iot.pem');
  process.env.IOT_CA_KEY_PATH = join(dir, 'iot-key.pem');
  process.env.IOT_CA_CHAIN_PATH = join(dir, 'iot.pem');
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  const { PkiService } = await import('./pki.service.js');
  pki = new PkiService();
  await pki.onModuleInit();
});

afterAll(() => rmSync(dir, { recursive: true, force: true }));

describe('the certificate revocation list', () => {
  it('lists the revoked serials, signed by the issuing CA', async () => {
    const revokedAt = new Date('2026-12-01T10:00:00Z');
    const pem = await pki.crlPem([
      { serial: '2b36378e6191a165', reason: 'released', revokedAt },
      // The top bit set: still a positive number in the list.
      { serial: '9f00aa11bb22cc33', reason: 'renewed', revokedAt },
    ]);
    // The label OpenSSL reads, and with it the broker.
    expect(pem.startsWith('-----BEGIN X509 CRL-----\n')).toBe(true);
    expect(pem.endsWith('-----END X509 CRL-----\n')).toBe(true);

    const crl = new x509.X509Crl(pem);
    expect(await crl.verify({ publicKey: ca })).toBe(true);
    expect(crl.issuer).toBe(ca.subject);
    expect(crl.entries).toHaveLength(2);
    expect(crl.findRevoked('2b36378e6191a165')?.reason).toBe(
      x509.X509CrlReason.cessationOfOperation,
    );
    const renewed = crl.findRevoked('9f00aa11bb22cc33');
    expect(renewed?.reason).toBe(x509.X509CrlReason.superseded);
    expect(renewed?.revocationDate.toISOString()).toBe(revokedAt.toISOString());
    expect(crl.findRevoked('0102030405060708')).toBeNull();
  });

  it('lasts 400 days, so a cloud that is down for weeks locks no gateway out', async () => {
    const before = Date.now();
    const crl = new x509.X509Crl(await pki.crlPem([]));
    expect(crl.entries).toHaveLength(0);
    // The list's times are whole seconds.
    expect(Math.abs(crl.thisUpdate.getTime() - before)).toBeLessThan(2000);
    expect(crl.nextUpdate!.getTime() - crl.thisUpdate.getTime()).toBe(400 * DAY_MS);
  });
});

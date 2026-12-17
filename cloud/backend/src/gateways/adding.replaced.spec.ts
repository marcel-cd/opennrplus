// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// First: @peculiar/x509 needs the reflect polyfill when it loads.
import 'reflect-metadata';
import { createHash, webcrypto } from 'node:crypto';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import * as x509 from '@peculiar/x509';
import { afterAll, beforeAll, describe, expect, it } from 'vitest';
import type { GatewayRequestRow } from '../db/schema/gateway-adding.js';
import { isReplacedHello, networkTaken, replacedProofMessage } from './adding.replaced.js';

const DAY_MS = 24 * 60 * 60 * 1000;
const ALG = { name: 'ECDSA', namedCurve: 'P-256', hash: 'SHA-256' };
const NET = 0x5c3a91e7;
const NONCE = Uint8Array.from({ length: 16 }, (_, i) => 0xf0 + i);

let dir: string;
let caKeys: webcrypto.CryptoKeyPair;
let pki: import('./pki.service.js').PkiService;

// An issuing CA of the test's own, in files as make-dev-ca.sh leaves them.
// `PkiService` imports `config/env.ts`: the paths are set before it loads.
beforeAll(async () => {
  x509.cryptoProvider.set(webcrypto as unknown as webcrypto.Crypto);
  caKeys = await webcrypto.subtle.generateKey(ALG, true, ['sign', 'verify']);
  const ca = await x509.X509CertificateGenerator.createSelfSigned({
    name: 'CN=Test IoT Issuing CA',
    keys: caKeys,
    signingAlgorithm: ALG,
    notBefore: new Date(Date.now() - DAY_MS),
    notAfter: new Date(Date.now() + DAY_MS),
    extensions: [new x509.BasicConstraintsExtension(true, 0, true)],
  });
  const key = await webcrypto.subtle.exportKey('pkcs8', caKeys.privateKey);
  dir = mkdtempSync(join(tmpdir(), 'onrp-replaced-'));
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

/** A gateway's key and its certificate request, as the host sends it in its hello. */
async function gatewayKey() {
  const keys = await webcrypto.subtle.generateKey(ALG, true, ['sign', 'verify']);
  const csr = await x509.Pkcs10CertificateRequestGenerator.create({
    name: 'CN=gateway',
    keys,
    signingAlgorithm: ALG,
  });
  const spki = new Uint8Array(await webcrypto.subtle.exportKey('spki', keys.publicKey));
  return { csrDer: new Uint8Array(csr.rawData), spki };
}

function verifies(proof: Uint8Array, message: Uint8Array<ArrayBuffer>, key = caKeys.publicKey) {
  return webcrypto.subtle.verify(
    { name: 'ECDSA', hash: 'SHA-256' },
    key,
    new Uint8Array(proof),
    message,
  );
}

const row = (over: Partial<GatewayRequestRow>) => ({ ...over }) as GatewayRequestRow;

describe('the proof that a board was replaced', () => {
  it('the key fingerprint: SHA-256 of the 91-octet SubjectPublicKeyInfo, as the gateway hashes it', async () => {
    const gw = await gatewayKey();
    // mbedtls_pk_write_pubkey_der() of a P-256 key: the uncompressed point, the named curve.
    expect(gw.spki).toHaveLength(91);
    expect(gw.spki[26]).toBe(0x04);
    const fp = await pki.keyFingerprint(gw.csrDer);
    expect(fp).toBe(createHash('sha256').update(gw.spki).digest('hex'));
  });

  it('signs "onrp-replaced" || the fingerprint || the Network ID, big endian || the nonce', () => {
    const fp = 'a1'.repeat(32);
    const m = replacedProofMessage(fp, NET, NONCE);
    expect(m).toHaveLength(13 + 32 + 4 + 16);
    expect(Buffer.from(m.subarray(0, 13)).toString('ascii')).toBe('onrp-replaced');
    expect(Buffer.from(m.subarray(13, 45)).toString('hex')).toBe(fp);
    expect(Buffer.from(m.subarray(45, 49)).toString('hex')).toBe('5c3a91e7');
    expect(Buffer.from(m.subarray(49)).toString('hex')).toBe(Buffer.from(NONCE).toString('hex'));
    expect(() => replacedProofMessage('a1'.repeat(31), NET, NONCE)).toThrow();
    expect(() => replacedProofMessage('zz'.repeat(32), NET, NONCE)).toThrow();
    expect(() => replacedProofMessage(fp, NET, new Uint8Array(0))).toThrow();
    expect(() => replacedProofMessage(fp, NET, new Uint8Array(17))).toThrow();
  });

  it('is r || s by the issuing CA: it verifies with its public key, for that key, network and nonce only', async () => {
    const gw = await gatewayKey();
    const fp = await pki.keyFingerprint(gw.csrDer);
    const proof = await pki.replacedProof(fp, NET, NONCE);
    const other = new Uint8Array(NONCE);
    other.set([(NONCE[15] ?? 0) ^ 0x01], 15);
    expect(proof).toHaveLength(64);
    expect(await verifies(proof, replacedProofMessage(fp, NET, NONCE))).toBe(true);
    expect(await verifies(proof, replacedProofMessage(fp, NET + 1, NONCE))).toBe(false);
    expect(await verifies(proof, replacedProofMessage('a1'.repeat(32), NET, NONCE))).toBe(false);
    expect(await verifies(proof, replacedProofMessage(fp, NET, other))).toBe(false);
    const key = await webcrypto.subtle.generateKey(ALG, true, ['sign', 'verify']);
    expect(await verifies(proof, replacedProofMessage(fp, NET, NONCE), key.publicKey)).toBe(false);
  });
});

describe('a replaced board', () => {
  it('is told so while its hello names the network the new board took', () => {
    const replaced = row({ state: 'replaced', replacedNetworkId: NET });
    expect(isReplacedHello(replaced, NET)).toBe(true);
    expect(isReplacedHello(replaced, NET + 1)).toBe(false);
    expect(isReplacedHello(replaced, 0)).toBe(false);
    expect(isReplacedHello(row({ state: 'replaced', replacedNetworkId: null }), 0)).toBe(false);
    expect(isReplacedHello(row({ state: 'pending', replacedNetworkId: NET }), NET)).toBe(false);
    expect(isReplacedHello(row({ state: 'ignored', replacedNetworkId: null }), NET)).toBe(false);
    expect(isReplacedHello(undefined, NET)).toBe(false);
  });

  it('the network the new board took: its own as the owner, else the one it restores or follows', () => {
    expect(networkTaken('owner', 0x11223344, NET)).toBe(0x11223344);
    expect(networkTaken('restore', 0x11223344, NET)).toBe(NET);
    expect(networkTaken('follower', 0, NET)).toBe(NET);
    expect(networkTaken('restore', 0x11223344, null)).toBeNull();
    expect(networkTaken('owner', 0, NET)).toBeNull();
  });
});

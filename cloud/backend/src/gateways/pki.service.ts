// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createHash, createPrivateKey, webcrypto } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import * as x509 from '@peculiar/x509';
import { env } from '../config/env.js';

// @peculiar/x509 reaches for WebCrypto via this provider. Node 22+ ships
// `globalThis.crypto` but we wire the explicit handle so the binding is
// not load-order dependent.
x509.cryptoProvider.set(webcrypto as unknown as webcrypto.Crypto);

// clientAuth EKU; spelled out so the OID is self-documenting.
const OID_CLIENT_AUTH = '1.3.6.1.5.5.7.3.2';

export interface SignedCertificate {
  // PEM is the canonical storage form (DB columns, cert.pem on disk).
  certPem: string;
  chainPem: string;
  // DER bytes for wire transport — saves the base64 + header overhead
  // on the protobuf enrol response (cert is ~30% smaller as DER).
  certDer: Uint8Array;
  chainCertsDer: Uint8Array[];
  serial: string;
  fingerprint: string;
  validUntil: Date;
}

/**
 * IoT PKI: loads the ECDSA P-256 issuing CA that `infra/ca/make-dev-ca.sh`
 * generated locally and signs gateway CSRs with it (@peculiar/x509 +
 * WebCrypto, no openssl at runtime). Dev keys only; an HSM-backed signer
 * is out of scope for now, `signCsr` / `revoke` / `crlPem` are where it
 * would plug in.
 */
@Injectable()
export class PkiService implements OnModuleInit {
  private readonly log = new Logger('Pki');
  private caCert: x509.X509Certificate | null = null;
  private caKey: webcrypto.CryptoKey | null = null;
  private chainPem: string | null = null;
  // Same chain split into per-cert DER blobs — pre-computed at boot so
  // the hot enrol path doesn't re-parse the PEM on every call.
  private chainCertsDer: Uint8Array[] | null = null;
  private revokedSerials = new Set<string>();

  async onModuleInit(): Promise<void> {
    const caCertPath = resolve(env.IOT_CA_CERT_PATH);
    const caKeyPath = resolve(env.IOT_CA_KEY_PATH);
    const chainPath = resolve(env.IOT_CA_CHAIN_PATH);
    try {
      const caCertPem = readFileSync(caCertPath, 'utf8');
      const caKeyPem = readFileSync(caKeyPath, 'utf8');
      this.chainPem = readFileSync(chainPath, 'utf8');
      this.chainCertsDer = this.splitChainPem(this.chainPem);
      this.caCert = new x509.X509Certificate(caCertPem);
      this.caKey = await this.importEcPrivateKey(caKeyPem);
      this.log.log(
        `loaded IoT issuing CA from ${caCertPath} (chain has ${this.chainCertsDer.length} cert(s))`,
      );
    } catch (err) {
      // Don't crash the backend — gateways enrolling will fail cleanly
      // with a clear error. Boot still succeeds so the rest of the
      // platform stays usable while the operator runs make-dev-ca.sh.
      this.log.warn(
        `IoT CA not loaded (${(err as Error).message}); ` +
          `enrolment will fail until ${env.IOT_CA_CERT_PATH} is readable. ` +
          `Run infra/ca/make-dev-ca.sh.`,
      );
    }
  }

  /**
   * Sign a CSR with the IoT issuing CA. Validates that the CSR's CN
   * matches `serial`, then issues an ECDSA P-256 client certificate
   * with `clientAuth` EKU + `URI:onrp://<serial>` SAN (the gateway
   * host's cert profile).
   *
   * Accepts either a PEM string (legacy / debug paths) or DER bytes
   * (the protobuf enrol wire). @peculiar/x509's Pkcs10CertificateRequest
   * ctor handles both shapes.
   */
  async signCsr(
    serial: string,
    csr: string | Uint8Array,
    ttlDays = 365,
  ): Promise<SignedCertificate> {
    if (!this.caCert || !this.caKey || !this.chainPem) {
      throw new Error(
        'IoT CA not loaded — set IOT_CA_CERT_PATH / IOT_CA_KEY_PATH or run infra/ca/make-dev-ca.sh',
      );
    }

    const csrObj = new x509.Pkcs10CertificateRequest(csr);
    // Backend already verified the claim token; the CN check stops a
    // confused-deputy bug where a gateway with a valid claim for serial
    // A submits a CSR for serial B.
    const cn = this.cnFromSubject(csrObj.subject);
    if (cn !== serial) {
      throw new Error(`CSR CN ${cn ?? '<missing>'} does not match serial ${serial}`);
    }

    // 64-bit positive serial — leading bit cleared so the ASN.1 INTEGER
    // stays positive (same convention the previous openssl-based path used).
    const serialBytes = new Uint8Array(8);
    webcrypto.getRandomValues(serialBytes);
    serialBytes[0]! &= 0x7f;
    const serialHex = Buffer.from(serialBytes).toString('hex');

    const notBefore = new Date();
    const notAfter = new Date(notBefore.getTime() + ttlDays * 24 * 60 * 60 * 1000);

    const publicKey = await csrObj.publicKey.export();
    const cert = await x509.X509CertificateGenerator.create({
      serialNumber: serialHex,
      subject: csrObj.subject,
      issuer: this.caCert.subject,
      notBefore,
      notAfter,
      signingKey: this.caKey,
      signingAlgorithm: { name: 'ECDSA', hash: 'SHA-256' },
      publicKey,
      // Criticality matches the original openssl extfile: only keyUsage
      // is critical; basicConstraints + EKU + SAN are non-critical. Both
      // are RFC-valid for end-entity certs, but keeping the wire shape
      // identical means deployed gateways don't need to widen any cert
      // checks they may have hard-coded.
      extensions: [
        new x509.BasicConstraintsExtension(false, undefined, false),
        new x509.KeyUsagesExtension(x509.KeyUsageFlags.digitalSignature, true),
        new x509.ExtendedKeyUsageExtension([OID_CLIENT_AUTH], false),
        new x509.SubjectAlternativeNameExtension([{ type: 'url', value: `onrp://${serial}` }]),
      ],
    });

    const certPem = cert.toString('pem');
    const certDer = new Uint8Array(cert.rawData);
    // SHA-256 over the DER body; matches `openssl x509 -fingerprint -sha256`.
    const fingerprint = createHash('sha256').update(certDer).digest('hex');

    this.log.log(
      `signed CSR for ${serial} · serial=${serialHex} · fp=${fingerprint.slice(0, 16)}…`,
    );
    return {
      certPem,
      chainPem: this.chainPem,
      certDer,
      chainCertsDer: this.chainCertsDer ?? [],
      serial: serialHex,
      fingerprint,
      validUntil: notAfter,
    };
  }

  async revoke(certSerial: string): Promise<void> {
    this.revokedSerials.add(certSerial);
    this.log.log(`revoked cert serial=${certSerial}`);
  }

  /**
   * Empty placeholder CRL. The broker/frontend can fetch unconditionally
   * without 404 handling. Real CRL signing is a Phase-4 nicety once
   * revocation matters in practice; until then the in-memory set above
   * + `gateways.status='revoked'` + the backend ingress identity check
   * stop a revoked cert from ingressing data.
   */
  async crlPem(): Promise<string> {
    return '-----BEGIN X509 CRL-----\n# CRL UNAVAILABLE\n-----END X509 CRL-----\n';
  }

  // --- internals ---

  private cnFromSubject(subject: string): string | null {
    // @peculiar/x509 renders subject as RFC 4514: "CN=GW-…, O=…".
    const m = subject.match(/CN\s*=\s*([^,]+)/);
    return m ? m[1]!.trim() : null;
  }

  private splitChainPem(pem: string): Uint8Array[] {
    // The chain file is a concatenation of `-----BEGIN CERTIFICATE-----`
    // blocks. Split, base64-decode each into DER. Order is preserved
    // (issuing CA first, root last) so the gateway can build its trust
    // path in the natural direction.
    const blocks = pem.match(/-----BEGIN CERTIFICATE-----[\s\S]*?-----END CERTIFICATE-----/g);
    if (!blocks) return [];
    return blocks.map((block) => {
      const b64 = block
        .replace(/-----BEGIN CERTIFICATE-----/g, '')
        .replace(/-----END CERTIFICATE-----/g, '')
        .replace(/\s+/g, '');
      return new Uint8Array(Buffer.from(b64, 'base64'));
    });
  }

  private async importEcPrivateKey(pem: string): Promise<webcrypto.CryptoKey> {
    // WebCrypto's importKey only takes PKCS#8 for ECDSA. openssl's
    // `ecparam -genkey` emits SEC1 (`BEGIN EC PRIVATE KEY`); `genpkey`
    // emits PKCS#8 (`BEGIN PRIVATE KEY`). Both flows are common in the
    // wild, so route SEC1 through Node's KeyObject which understands
    // both and re-export as PKCS#8 DER.
    const isPkcs8 = /-----BEGIN PRIVATE KEY-----/.test(pem);
    const pkcs8Der = isPkcs8
      ? Buffer.from(
          pem
            .replace(/-----BEGIN PRIVATE KEY-----/g, '')
            .replace(/-----END PRIVATE KEY-----/g, '')
            .replace(/\s+/g, ''),
          'base64',
        )
      : createPrivateKey({ key: pem, format: 'pem' }).export({
          format: 'der',
          type: 'pkcs8',
        });
    return webcrypto.subtle.importKey(
      'pkcs8',
      pkcs8Der,
      { name: 'ECDSA', namedCurve: 'P-256' },
      false,
      ['sign'],
    );
  }
}

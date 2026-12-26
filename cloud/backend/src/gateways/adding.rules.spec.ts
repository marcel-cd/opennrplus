// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import {
  CERT_RENEW_DAYS,
  cameDirect,
  certDue,
  hashPairingCode,
  isLanAddress,
  isLocalUrl,
  lanAddressOf,
  newPairingCode,
  nextGatewayCode,
  normalisePairingCode,
  ownAddress,
  shortFingerprint,
} from './adding.rules.js';

describe('adding a gateway: the rules (G1)', () => {
  it('takes a hello without a pairing code only from the LAN', () => {
    for (const ip of [
      '192.168.1.20',
      '10.0.0.7',
      '172.16.5.1',
      '172.31.255.2',
      '169.254.3.4',
      'fe80::1',
      'fd12:3456::9',
      '::ffff:192.168.1.20',
    ]) {
      expect(isLanAddress(ip), ip).toBe(true);
    }
    for (const ip of [
      '8.8.8.8',
      // The cloud's own host: a proxy there, never a gateway.
      '127.0.0.1',
      '::1',
      '172.32.0.1',
      '172.15.0.1',
      '193.168.1.1',
      '2a02:1234::1',
      '::ffff:8.8.8.8',
      '',
      undefined,
    ]) {
      expect(isLanAddress(ip), String(ip)).toBe(false);
    }
  });

  it("does not take a proxy's word for where a hello comes from", () => {
    expect(cameDirect({ host: 'cloud.local:3000' })).toBe(true);
    expect(cameDirect({ 'x-forwarded-for': '192.168.1.20' })).toBe(false);
    expect(cameDirect({ forwarded: 'for=192.168.1.20' })).toBe(false);
    expect(cameDirect({ 'x-real-ip': '10.0.0.7' })).toBe(false);
  });

  it('knows an address no gateway can use', () => {
    for (const u of ['http://localhost:5173', 'http://127.0.0.1:3000', 'http://[::1]:3000', 'x']) {
      expect(isLocalUrl(u), u).toBe(true);
    }
    expect(isLocalUrl('https://cloud.example')).toBe(false);
    expect(isLocalUrl('http://192.168.1.10:3000')).toBe(false);
  });

  it("keeps a gateway's address only when it is in the cloud's own network", () => {
    expect(lanAddressOf('::ffff:192.168.1.59', true)).toBe('192.168.1.59');
    expect(lanAddressOf('192.168.1.59', false)).toBeNull(); // a proxy's, not the gateway's
    expect(lanAddressOf('84.20.1.7', true)).toBeNull();
    expect(lanAddressOf(undefined, true)).toBeNull();
  });

  it("tells the cloud's own address in the gateway's network", () => {
    expect(ownAddress('::ffff:192.168.1.10', 3000)).toBe('192.168.1.10:3000');
    expect(ownAddress('fd00::1', 3000)).toBe('[fd00::1]:3000');
    expect(ownAddress('84.20.1.7', 3000)).toBeNull();
    expect(ownAddress(undefined, undefined)).toBeNull();
  });

  it('shows a fingerprint in four groups', () => {
    expect(shortFingerprint('3f9a2c7188b0e4d2ffff0000')).toBe('3F9A-2C71-88B0-E4D2');
  });

  it('makes pairing codes that read the same however they are typed', () => {
    const code = newPairingCode();
    expect(code).toMatch(/^[A-HJ-KM-NP-Z2-9]{4}-[A-HJ-KM-NP-Z2-9]{4}$/);
    expect(normalisePairingCode(` ${code.toLowerCase().replace('-', ' ')} `)).toBe(
      code.replace('-', ''),
    );
    expect(hashPairingCode(code.toLowerCase())).toBe(hashPairingCode(code));
    expect(hashPairingCode(code)).not.toBe(hashPairingCode(newPairingCode()));
  });

  it('names a new gateway with the first free number', () => {
    expect(nextGatewayCode([])).toBe('GW-01');
    expect(nextGatewayCode(['GW-01', 'gw-02', 'Hall'])).toBe('GW-03');
    expect(nextGatewayCode(['GW-02'])).toBe('GW-01');
  });

  it('renews a certificate in its last 60 days, not before', () => {
    const now = new Date('2026-12-07T12:00:00Z');
    const left = (days: number) => new Date(now.getTime() + days * 24 * 60 * 60 * 1000);
    expect(CERT_RENEW_DAYS).toBe(60);
    // Just issued, and a day before the 60 begin.
    expect(certDue(left(365), now)).toBe(false);
    expect(certDue(left(61), now)).toBe(false);
    expect(certDue(left(60), now)).toBe(false);
    expect(certDue(new Date(left(60).getTime() - 1), now)).toBe(true);
    expect(certDue(left(59), now)).toBe(true);
    expect(certDue(left(1), now)).toBe(true);
    // Expired while the gateway was off: renewed too.
    expect(certDue(left(-30), now)).toBe(true);
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';
import { inspect } from 'node:util';
import { describe, expect, it } from 'vitest';
import { SEALED_OVERHEAD, SECRETS_SEALED, SecretBox, type SecretPlace } from './secret-box.js';

const KEY = randomBytes(32);
const box = new SecretBox(KEY);
const VALUE = randomBytes(89);
const PLACE: SecretPlace = {
  table: 'node_registry',
  column: 'join_record',
  row: '128567378726f2b2',
};

describe('SecretBox: AES-256-GCM with the value bound to its place', () => {
  it('opens what it sealed, in the stored form version | nonce | ciphertext | tag', () => {
    const stored = box.seal(VALUE, PLACE);
    expect(stored.length).toBe(VALUE.length + SEALED_OVERHEAD);
    expect(stored[0]).toBe(SECRETS_SEALED);
    expect(box.open(stored, PLACE).equals(VALUE)).toBe(true);
    // An empty value too.
    expect(box.open(box.seal(new Uint8Array(0), PLACE), PLACE).length).toBe(0);
  });

  it('a new nonce for every value: the same value twice is stored twice differently', () => {
    const a = box.seal(VALUE, PLACE);
    const b = box.seal(VALUE, PLACE);
    expect(a.subarray(1, 13).equals(b.subarray(1, 13))).toBe(false);
    expect(a.equals(b)).toBe(false);
    // The value itself is nowhere in it.
    expect(a.includes(VALUE.subarray(0, 16))).toBe(false);
  });

  it('does not open with another key', () => {
    const stored = box.seal(VALUE, PLACE);
    const other = new SecretBox(randomBytes(32));
    expect(() => other.open(stored, PLACE)).toThrow(/does not open/);
    expect(other.tryOpen(stored, PLACE)).toBeNull();
  });

  it('does not open in another row, column or table: a moved value fails', () => {
    const stored = box.seal(VALUE, PLACE);
    expect(box.tryOpen(stored, { ...PLACE, row: '128567378726f2b3' })).toBeNull();
    expect(box.tryOpen(stored, { ...PLACE, column: 'public_key' })).toBeNull();
    expect(box.tryOpen(stored, { ...PLACE, table: 'network' })).toBeNull();
    // The parts cannot be shifted from one into the other.
    const a = box.seal(VALUE, { table: 'ab', column: 'c', row: 'd' });
    expect(box.tryOpen(a, { table: 'a', column: 'bc', row: 'd' })).toBeNull();
  });

  it('does not open when any octet changed: version, nonce, ciphertext or tag', () => {
    const stored = box.seal(VALUE, PLACE);
    for (let i = 0; i < stored.length; i++) {
      const tampered = Buffer.from(stored);
      tampered[i] = (tampered[i] ?? 0) ^ 0x01;
      expect(box.tryOpen(tampered, PLACE), `octet ${i}`).toBeNull();
    }
    expect(box.tryOpen(stored.subarray(0, stored.length - 1), PLACE)).toBeNull();
    expect(box.tryOpen(Buffer.concat([stored, Buffer.from([0])]), PLACE)).toBeNull();
  });

  it('a plain value is no stored form', () => {
    expect(box.tryOpen(VALUE.subarray(0, 16), PLACE)).toBeNull();
    expect(box.tryOpen(new Uint8Array(0), PLACE)).toBeNull();
  });

  it('takes only a 32-octet key, and shows it nowhere', () => {
    expect(() => new SecretBox(randomBytes(16))).toThrow(/32/);
    const shown = JSON.stringify({ box }) + inspect(box, { showHidden: true, depth: 5 });
    expect(shown).not.toContain(KEY.toString('hex'));
    expect(shown).not.toContain(KEY.toString('base64'));
    expect(shown).not.toMatch(/<Buffer/);
    // An error says where, never what.
    const stored = box.seal(VALUE, PLACE);
    const open = () => new SecretBox(randomBytes(32)).open(stored, PLACE);
    expect(open).toThrow('the secret in node_registry.join_record does not open with this key');
  });
});

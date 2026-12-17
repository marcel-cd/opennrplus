// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The cloud's secrets at rest (doc/gateway/network-owner.org, "The
 * cloud"): the network's MAC keys and join key (J3, K2) and each node's
 * join record are kept encrypted in the database, with a key that is not
 * in it (SECRETS_KEY, the cloud's environment). A stolen database or backup
 * alone gives none of them.
 *
 * AES-256-GCM, a random 12-octet nonce per value. Stored form:
 * version (1) | nonce (12) | ciphertext | tag (16), 29 octets more than the
 * value. The additional data binds a value to its place — table, column and
 * the row's key — so it opens nowhere else: a value moved to another row or
 * column does not open.
 */

import { createCipheriv, createDecipheriv, randomBytes } from 'node:crypto';

/** The stored form's first octet, and `secrets_version` of a row whose secrets are in it. */
export const SECRETS_SEALED = 1;
/** `secrets_version` of a row written before: its secrets plain. */
export const SECRETS_PLAIN = 0;

export const SECRETS_KEY_OCTETS = 32;
const NONCE_OCTETS = 12;
const TAG_OCTETS = 16;
/** What the stored form adds to a value. */
export const SEALED_OVERHEAD = 1 + NONCE_OCTETS + TAG_OCTETS;

/** Where a value is kept: it opens only there. */
export interface SecretPlace {
  table: string;
  column: string;
  /** The row's key as text (a UUID, an EUI-64 in hex). */
  row: string;
}

/** The additional data: the version, then the place, its parts apart by a 0 octet. */
function additionalData(place: SecretPlace): Buffer {
  const where = `${place.table}\0${place.column}\0${place.row}`;
  return Buffer.concat([Buffer.from([SECRETS_SEALED]), Buffer.from(where, 'utf8')]);
}

/** Seals and opens the secrets with the one key. Its key shows in no log and no JSON. */
export class SecretBox {
  readonly #key: Buffer;

  constructor(key: Uint8Array) {
    if (key.length !== SECRETS_KEY_OCTETS) {
      throw new Error(`the secrets key is ${key.length} octets, not ${SECRETS_KEY_OCTETS}`);
    }
    this.#key = Buffer.from(key);
  }

  /** The value in its stored form, for that place. */
  seal(value: Uint8Array, place: SecretPlace): Buffer {
    const nonce = randomBytes(NONCE_OCTETS);
    const cipher = createCipheriv('aes-256-gcm', this.#key, nonce, { authTagLength: TAG_OCTETS });
    cipher.setAAD(additionalData(place));
    const body = Buffer.concat([cipher.update(value), cipher.final()]);
    return Buffer.concat([Buffer.from([SECRETS_SEALED]), nonce, body, cipher.getAuthTag()]);
  }

  /**
   * The value of a stored form. Throws when it does not open: another key,
   * another place, a changed octet, or not a stored form at all. The error
   * names none of the octets.
   */
  open(stored: Uint8Array, place: SecretPlace): Buffer {
    const s = Buffer.from(stored);
    if (s.length < SEALED_OVERHEAD || s[0] !== SECRETS_SEALED) {
      throw new Error('not a stored secret of version 1');
    }
    const nonce = s.subarray(1, 1 + NONCE_OCTETS);
    const body = s.subarray(1 + NONCE_OCTETS, s.length - TAG_OCTETS);
    const decipher = createDecipheriv('aes-256-gcm', this.#key, nonce, {
      authTagLength: TAG_OCTETS,
    });
    decipher.setAAD(additionalData(place));
    decipher.setAuthTag(s.subarray(s.length - TAG_OCTETS));
    try {
      return Buffer.concat([decipher.update(body), decipher.final()]);
    } catch {
      throw new Error(`the secret in ${place.table}.${place.column} does not open with this key`);
    }
  }

  /** The value, or null when it does not open. */
  tryOpen(stored: Uint8Array, place: SecretPlace): Buffer | null {
    try {
      return this.open(stored, place);
    } catch {
      return null;
    }
  }

  toJSON(): string {
    return '[SecretBox]';
  }
}

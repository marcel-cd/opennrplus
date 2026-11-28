// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createHash, randomBytes, timingSafeEqual } from 'node:crypto';
import { Injectable } from '@nestjs/common';

// 16 base32 characters → 80 bits of entropy. The server stores only
// SHA-256(token).
const BASE32 = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789'; // skip 0/O/1/I/L for legibility
const TOKEN_LENGTH = 16;

export interface IssuedClaimToken {
  plaintext: string;
  hash: string;
  expiresAt: Date;
}

@Injectable()
export class ClaimService {
  /**
   * Mint a fresh claim token. The plaintext only ever leaves this method
   * via the immediate API response; subsequent reads (audit, side-list
   * status chip, etc.) only get the hash.
   */
  issue(ttlSeconds: number = 7 * 24 * 60 * 60): IssuedClaimToken {
    const buf = randomBytes(TOKEN_LENGTH);
    let plaintext = '';
    for (let i = 0; i < TOKEN_LENGTH; i++) {
      plaintext += BASE32[buf[i]! % BASE32.length];
    }
    const hash = this.hash(plaintext);
    const expiresAt = new Date(Date.now() + ttlSeconds * 1000);
    return { plaintext, hash, expiresAt };
  }

  hash(plaintext: string): string {
    return createHash('sha256').update(plaintext, 'utf8').digest('hex');
  }

  /** Constant-time hash comparison so an attacker can't time-side-channel. */
  verify(plaintext: string, expectedHash: string): boolean {
    const candidate = Buffer.from(this.hash(plaintext), 'hex');
    const expected = Buffer.from(expectedHash, 'hex');
    if (candidate.length !== expected.length) return false;
    return timingSafeEqual(candidate, expected);
  }
}

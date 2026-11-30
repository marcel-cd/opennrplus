// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';

/**
 * A random DECT NR+ Network ID: neither its 24 MSB nor its 8 LSB may be
 * zero (TS 103 636-4 4.2.3.1 — the LSB go into every physical header).
 */
export function randomNetworkId(random: (n: number) => Uint8Array = randomBytes): number {
  for (;;) {
    const b = random(4);
    const id = (((b[0] ?? 0) << 24) | ((b[1] ?? 0) << 16) | ((b[2] ?? 0) << 8) | (b[3] ?? 0)) >>> 0;
    if ((id & 0xff) !== 0 && id >>> 8 !== 0) return id;
  }
}

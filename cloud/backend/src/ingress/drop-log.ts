// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * A frame from a node without a joined device is shed (the join is
 * CoJP's job), but noted once per node and interval, so the path radio →
 * gateway → cloud is visible before the join exists.
 */
export class DropLog {
  private readonly last = new Map<string, number>();

  constructor(
    private readonly intervalMs = 60_000,
    private readonly maxKeys = 1_000,
  ) {}

  /** True when `key` was not noted within the interval (and notes it now). */
  shouldLog(key: string, nowMs = Date.now()): boolean {
    const at = this.last.get(key);
    if (at !== undefined && nowMs - at < this.intervalMs) return false;
    if (at === undefined && this.last.size >= this.maxKeys) this.prune(nowMs);
    this.last.set(key, nowMs);
    return true;
  }

  // Old entries go first; if all are recent, the map starts over.
  private prune(nowMs: number): void {
    for (const [k, at] of this.last) {
      if (nowMs - at >= this.intervalMs) this.last.delete(k);
    }
    if (this.last.size >= this.maxKeys) this.last.clear();
  }
}

// doc/gateway/host-link.org, "Identity": 02:4f:4e:52 + the Long RD ID.
const PSEUDO_PREFIX = '024f4e52';

/** "024f4e5212345678 (pseudo EUI-64 of Long RD ID 0x12345678)" or the EUI. */
export function describeEui(eui64Hex: string): string {
  const hex = eui64Hex.toLowerCase();
  if (hex.length === 16 && hex.startsWith(PSEUDO_PREFIX)) {
    return `${hex} (pseudo EUI-64 of Long RD ID 0x${hex.slice(8)})`;
  }
  return hex;
}

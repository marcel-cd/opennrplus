// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/** How many messages and words the cloud holds for one gateway while it is away. */
export const PEER_HOLD_MAX = 32;

/** Something held, until it is over (ms on the hold's clock). */
export interface Holdable {
  until: number;
}

/**
 * What the cloud holds for each gateway that is away (rule D2,
 * doc/cloud/peer.org): at most `max` per gateway, oldest first; one more
 * pushes the oldest out. In memory only: what is held lives minutes, and
 * its senders give up by themselves when a restart loses it. The clock is
 * the caller's (`now`, ms).
 */
export class PeerHold<T extends Holdable> {
  private readonly held = new Map<string, T[]>();

  constructor(
    private readonly now: () => number = Date.now,
    private readonly max = PEER_HOLD_MAX,
  ) {}

  /** Hold `item` for the gateway `gatewayId`; returns what that pushed out, if anything. */
  put(gatewayId: string, item: T): T | undefined {
    const list = this.held.get(gatewayId) ?? [];
    list.push(item);
    this.held.set(gatewayId, list);
    return list.length > this.max ? list.shift() : undefined;
  }

  /** Everything held for a gateway, taken out, oldest first (over or not). */
  take(gatewayId: string): T[] {
    const list = this.held.get(gatewayId) ?? [];
    this.held.delete(gatewayId);
    return list;
  }

  /** What is over, taken out of every gateway's hold. */
  sweep(): T[] {
    const t = this.now();
    const over: T[] = [];
    for (const [gatewayId, list] of this.held) {
      const live = list.filter((i) => i.until > t);
      for (const i of list) if (i.until <= t) over.push(i);
      if (live.length > 0) this.held.set(gatewayId, live);
      else this.held.delete(gatewayId);
    }
    return over;
  }

  /** The gateways something is held for. */
  gateways(): string[] {
    return [...this.held.keys()];
  }

  /** How many are held for a gateway. */
  count(gatewayId: string): number {
    return this.held.get(gatewayId)?.length ?? 0;
  }
}

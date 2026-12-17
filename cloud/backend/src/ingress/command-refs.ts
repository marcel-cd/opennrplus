// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/** What a reference belongs to. */
export interface CommandRefEntry {
  /** The node the message went to, and the gateway it went through. */
  eui64Hex: string;
  gatewayCode: string;
  /** A node app's own message (app/<eui64>/down), not one of the backend's commands. */
  app: boolean;
  /** The MQTT 5 correlation data the app's backend gave its message, if any. */
  correlationData?: Buffer;
}

/** How long a reference is kept: after that its result is no longer expected. */
export const COMMAND_REF_KEEP_MS = 10 * 60_000;

const REF_MAX = 0xffffffff;

/**
 * The cloud's references for confirmed messages to nodes
 * (DeviceCommandFrame.ref): a fresh number for each, 1 to 2^32 - 1, and
 * for ten minutes what it belongs to, so the gateway's word on what became
 * of it (DeviceCommandResult) finds its message. In memory only: after a
 * restart of the backend the results of the messages before it are not
 * known any more. The count starts at a random number, so a late result
 * from before a restart does not meet a new message's reference.
 */
export class CommandRefs {
  private readonly kept = new Map<number, CommandRefEntry & { until: number }>();
  private next: number;

  constructor(
    private readonly now: () => number = Date.now,
    start = 1 + Math.floor(Math.random() * REF_MAX),
  ) {
    this.next = start;
  }

  /** A fresh reference for a message, remembered. */
  issue(entry: CommandRefEntry): number {
    const t = this.now();
    // Oldest first (a Map keeps the order they were put in): drop what is over.
    for (const [ref, e] of this.kept) {
      if (e.until > t) break;
      this.kept.delete(ref);
    }
    const ref = this.next;
    // After 2^32 - 1 comes 1: 0 means "no reference" on the wire.
    this.next = ref >= REF_MAX ? 1 : ref + 1;
    this.kept.delete(ref);
    this.kept.set(ref, { ...entry, until: t + COMMAND_REF_KEEP_MS });
    return ref;
  }

  /**
   * What a result's reference belongs to, once: null when it is not known,
   * over, or not of this node through this gateway (then it stays for the
   * right one).
   */
  take(ref: number, eui64Hex: string, gatewayCode: string): CommandRefEntry | null {
    const e = this.kept.get(ref);
    if (!e || e.eui64Hex !== eui64Hex || e.gatewayCode !== gatewayCode) return null;
    this.kept.delete(ref);
    if (e.until <= this.now()) return null;
    const { until: _until, ...entry } = e;
    return entry;
  }
}

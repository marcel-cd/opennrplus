// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { GATEWAY_ONLINE_THRESHOLD_MS } from '@opennrplus/shared';
import type { DecodedPeerMessage, DecodedPeerWord } from '@opennrplus/shared/mqtt/encoding';
import type { onrp } from '@opennrplus/shared/proto';
import { longRdIdHex } from '../gateways/long-rd-id.js';
import type { ServingGateway } from '../nodes/serving-gateway.js';
import { PeerHold } from './peer-hold.js';

/** What the relay sends a gateway on tb/<gw>/peer/cmd. */
export type PeerDownlink =
  | { peerMessage: onrp.peer.IPeerMessage }
  | { peerWord: onrp.peer.IPeerWord };

/** What the relay needs of the cloud. */
export interface PeerRelayDeps {
  /** The gateway that serves the node with this Long RD ID; null: none. */
  serving(longRdId: number): Promise<ServingGateway | null>;
  /** These gateways as they are now; one that was removed is missing. */
  gateways(ids: string[]): Promise<ServingGateway[]>;
  publish(gatewayCode: string, out: PeerDownlink): void;
  log: { log(message: string): void; debug(message: string): void };
  /** The clock, ms. */
  now?: () => number;
}

/** A message or a word on its way: when the cloud got it, until when it lives, whence. */
type Held = { receivedAt: number; until: number; from: string } & (
  | { message: DecodedPeerMessage }
  | { word: DecodedPeerWord }
);

/**
 * A node's message to a node under another gateway, and the word on it
 * (rule D2, doc/cloud/peer.org). The gateways never talk to each other:
 * the cloud sends a message to the gateway that serves its destination
 * (the first gateway itself, when it does), a word to the one that serves
 * the message's sender, and holds either while that gateway is away.
 *
 * A message's age grows by the time the cloud held it; one whose age
 * reaches its life is dropped, never sent. A dropped QoS 1 message gets
 * its sender a word: not delivered.
 */
export class PeerRelay {
  private readonly now: () => number;
  private readonly hold: PeerHold<Held>;

  constructor(private readonly deps: PeerRelayDeps) {
    this.now = deps.now ?? Date.now;
    this.hold = new PeerHold<Held>(this.now);
  }

  /** A message from the gateway `from` (its code). */
  async message(m: DecodedPeerMessage, from: string): Promise<void> {
    const t = this.now();
    // Its life is counted from its age, or from now when that is not known.
    const item: Held = { message: m, receivedAt: t, until: t + m.lifeMs - (m.ageMs ?? 0), from };
    if (item.until <= t) return this.drop(item, 'its life is over');
    const gw = await this.deps.serving(m.toLongRdId);
    if (!gw) return this.drop(item, 'the destination is unknown');
    await this.send(gw, item);
  }

  /** A word on a message, from the gateway `from` or the cloud's own. */
  async word(w: DecodedPeerWord, from: string): Promise<void> {
    const t = this.now();
    // No age in a word: its life is counted from when the cloud got it.
    const item: Held = { word: w, receivedAt: t, until: t + w.lifeMs, from };
    const gw = await this.deps.serving(w.toLongRdId);
    if (!gw) return this.drop(item, 'the node is unknown');
    await this.send(gw, item);
  }

  /** A gateway came online: what is held for it goes out. */
  async flush(gatewayId: string): Promise<void> {
    if (this.hold.count(gatewayId) === 0) return;
    const [gw] = await this.deps.gateways([gatewayId]);
    await this.flushTo(gatewayId, gw);
  }

  /**
   * Every few seconds: what is over is dropped, and what is held for a
   * gateway that is back goes out — also when its `online` came between
   * the presence the relay read and the hold.
   */
  async sweep(): Promise<void> {
    for (const i of this.hold.sweep()) await this.drop(i, 'its life is over');
    const ids = this.hold.gateways();
    if (ids.length === 0) return;
    for (const gw of await this.deps.gateways(ids)) {
      if (this.online(gw)) await this.flushTo(gw.id, gw);
    }
  }

  private async flushTo(gatewayId: string, gw: ServingGateway | undefined): Promise<void> {
    for (const i of this.hold.take(gatewayId)) {
      if (gw) await this.publish(gw, i);
      else await this.drop(i, 'its gateway was removed');
    }
  }

  /** Sent now when the gateway is online, else held for it. */
  private async send(gw: ServingGateway, item: Held): Promise<void> {
    if (this.online(gw)) return this.publish(gw, item);
    const out = this.hold.put(gw.id, item);
    this.deps.log.debug(`${describe(item)} held for ${gw.code}: it is away`);
    if (out) await this.drop(out, `the hold for ${gw.code} is full`);
  }

  /** Online as the gateways service has it: heard within the threshold. */
  private online(gw: ServingGateway): boolean {
    return (
      gw.lastSeenAt !== null && this.now() - gw.lastSeenAt.getTime() < GATEWAY_ONLINE_THRESHOLD_MS
    );
  }

  private async publish(gw: ServingGateway, item: Held): Promise<void> {
    const t = this.now();
    if (item.until <= t) return this.drop(item, 'its life is over');
    if ('word' in item) {
      const w = item.word;
      // What is left of its life goes with it: "held at most this long on
      // its way back" counts the cloud's hold too.
      this.deps.publish(gw.code, {
        peerWord: {
          toLongRdId: w.toLongRdId,
          num: w.num,
          delivered: w.delivered,
          lifeMs: item.until - t,
        },
      });
    } else {
      const m = item.message;
      this.deps.publish(gw.code, {
        peerMessage: {
          fromLongRdId: m.fromLongRdId,
          toLongRdId: m.toLongRdId,
          endpoint: m.endpoint,
          qos: m.qos,
          num: m.num,
          hops: m.hops,
          // Its age grows by the cloud's hold; one not known stays so.
          ...(m.ageMs !== undefined ? { ageMs: m.ageMs + (t - item.receivedAt) } : {}),
          lifeMs: m.lifeMs,
          payload: m.payload,
        },
      });
    }
    this.deps.log.debug(`${describe(item)} sent to ${gw.code}`);
  }

  /** Logged; a QoS 1 message gets its sender a word: not delivered. */
  private async drop(item: Held, why: string): Promise<void> {
    this.deps.log.log(`drop ${describe(item)}: ${why}`);
    if (!('message' in item) || item.message.qos !== 1) return;
    const m = item.message;
    await this.word(
      { ts: m.ts, toLongRdId: m.fromLongRdId, num: m.num, delivered: false, lifeMs: m.lifeMs },
      'cloud',
    );
  }
}

function describe(item: Held): string {
  if ('word' in item) {
    const w = item.word;
    const what = w.delivered ? 'delivered' : 'not delivered';
    return `peer word for ${longRdIdHex(w.toLongRdId)} #${w.num} (${what}) from ${item.from}`;
  }
  const m = item.message;
  return `peer message ${longRdIdHex(m.fromLongRdId)} to ${longRdIdHex(m.toLongRdId)} #${m.num} (QoS ${m.qos}) from ${item.from}`;
}

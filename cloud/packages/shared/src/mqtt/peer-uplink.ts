// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A node's message to a node under another gateway, and the word on one,
// as a gateway publishes them on tb/<gw>/gw/peer (proto/peer_001.proto,
// rule D2): the cloud sends them on to the gateway that serves the other
// end.

import type { onrp } from '../proto/generated/uplinks.js';
import { present } from './frame-fields.js';

/** A node's message to a node under another gateway. */
export interface DecodedPeerMessage {
  ts: Date;
  fromLongRdId: number;
  toLongRdId: number;
  /** The app's endpoint, as the sender gave it. */
  endpoint: number;
  qos: 0 | 1;
  /** The sender's number of it, for the word. */
  num: number;
  /** The hops up to the first gateway. */
  hops: number;
  /** How long it has been on its way, ms; absent: not known. */
  ageMs?: number;
  /** Its life, ms (the network's cvg.arq_life_ms). */
  lifeMs: number;
  /** The app's octets. */
  payload: Uint8Array;
}

/** What became of a QoS 1 message, for its sender. */
export interface DecodedPeerWord {
  ts: Date;
  /** The sender of the message. */
  toLongRdId: number;
  num: number;
  delivered: boolean;
  /** Held at most this long on its way back, ms. */
  lifeMs: number;
}

export function decodePeerMessage(m: onrp.peer.IPeerMessage, ts: Date): DecodedPeerMessage {
  const qos = m.qos ?? 0;
  if (qos > 1) throw new Error(`peer_message.qos ${qos} unknown`);
  return {
    ts,
    fromLongRdId: m.fromLongRdId ?? 0,
    toLongRdId: m.toLongRdId ?? 0,
    endpoint: m.endpoint ?? 0,
    qos: qos === 1 ? 1 : 0,
    num: m.num ?? 0,
    hops: m.hops ?? 0,
    ...(present(m.ageMs) ? { ageMs: m.ageMs } : {}),
    lifeMs: m.lifeMs ?? 0,
    // A copy: the message may be held a while, the frame it came in not.
    payload: new Uint8Array(m.payload ?? []),
  };
}

export function decodePeerWord(w: onrp.peer.IPeerWord, ts: Date): DecodedPeerWord {
  return {
    ts,
    toLongRdId: w.toLongRdId ?? 0,
    num: w.num ?? 0,
    delivered: w.delivered ?? false,
    lifeMs: w.lifeMs ?? 0,
  };
}

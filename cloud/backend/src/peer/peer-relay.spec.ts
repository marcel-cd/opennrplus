// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { GATEWAY_ONLINE_THRESHOLD_MS } from '@opennrplus/shared';
import type { DecodedPeerMessage, DecodedPeerWord } from '@opennrplus/shared/mqtt/encoding';
import { describe, expect, it } from 'vitest';
import { PEER_HOLD_MAX } from './peer-hold.js';
import { type PeerDownlink, PeerRelay } from './peer-relay.js';

// The cloud's relay between gateways (rule D2, doc/cloud/peer.org): a node
// under gateway A (SENDER) sends to a node under gateway B (DEST).

const A = 'id-a';
const B = 'id-b';
const CODES: Record<string, string> = { [A]: 'GW-A', [B]: 'GW-B' };
const SENDER = 0x0123;
const DEST = 0x0456;
const LIFE = 60_000;

function setup() {
  const c = { t: 1_800_000_000_000 };
  const lastSeen = new Map<string, Date>([
    [A, new Date(c.t)],
    [B, new Date(c.t)],
  ]);
  const servedBy = new Map<number, string>([
    [SENDER, A],
    [DEST, B],
  ]);
  const removed = new Set<string>();
  const gw = (id: string) => ({ id, code: CODES[id]!, lastSeenAt: lastSeen.get(id) ?? null });
  const sent: { code: string; out: PeerDownlink }[] = [];
  const logs: string[] = [];
  const relay = new PeerRelay({
    serving: async (longRdId) => {
      const id = servedBy.get(longRdId);
      return id ? gw(id) : null;
    },
    gateways: async (ids) => ids.filter((id) => !removed.has(id)).map(gw),
    publish: (code, out) => sent.push({ code, out }),
    log: { log: (m) => logs.push(m), debug: () => {} },
    now: () => c.t,
  });
  return {
    c,
    relay,
    sent,
    logs,
    servedBy,
    removed,
    // Away: last heard a threshold ago, as the gateways service counts it.
    away: (id: string) => lastSeen.set(id, new Date(c.t - GATEWAY_ONLINE_THRESHOLD_MS)),
    back: (id: string) => lastSeen.set(id, new Date(c.t)),
  };
}

function message(fields: Partial<DecodedPeerMessage> = {}): DecodedPeerMessage {
  return {
    ts: new Date(0),
    fromLongRdId: SENDER,
    toLongRdId: DEST,
    endpoint: 0x8001,
    qos: 1,
    num: 7,
    hops: 2,
    ageMs: 1_000,
    lifeMs: LIFE,
    payload: new Uint8Array([1, 2, 3]),
    ...fields,
  };
}

function word(fields: Partial<DecodedPeerWord> = {}): DecodedPeerWord {
  return { ts: new Date(0), toLongRdId: SENDER, num: 7, delivered: true, lifeMs: LIFE, ...fields };
}

/** The not-delivered word a dropped QoS 1 message gets its sender, through A. */
const NOT_DELIVERED = {
  code: 'GW-A',
  out: { peerWord: { toLongRdId: SENDER, num: 7, delivered: false, lifeMs: LIFE } },
};

describe('a node’s message to a node under another gateway', () => {
  it('goes to the gateway that serves its destination, as it came', async () => {
    const s = setup();
    await s.relay.message(message(), 'GW-A');
    const { ts: _ts, ...fields } = message();
    expect(s.sent).toEqual([{ code: 'GW-B', out: { peerMessage: fields } }]);
  });

  it('goes back to the first gateway when that one serves the destination', async () => {
    const s = setup();
    s.servedBy.set(DEST, A);
    await s.relay.message(message(), 'GW-A');
    expect(s.sent.map((m) => m.code)).toEqual(['GW-A']);
  });

  it('is held while that gateway is away and sent when it is online', async () => {
    const s = setup();
    s.away(B);
    await s.relay.message(message(), 'GW-A');
    expect(s.sent).toEqual([]);
    s.c.t += 5_000;
    s.back(B);
    await s.relay.flush(B);
    expect(s.sent.map((m) => m.code)).toEqual(['GW-B']);
    await s.relay.flush(B); // once
    expect(s.sent).toHaveLength(1);
  });

  it('is sent by the sweep to a gateway that is back without the online word', async () => {
    const s = setup();
    s.away(B);
    await s.relay.message(message(), 'GW-A');
    await s.relay.sweep();
    expect(s.sent).toEqual([]);
    s.back(B);
    await s.relay.sweep();
    expect(s.sent.map((m) => m.code)).toEqual(['GW-B']);
  });

  it('ages by the time the cloud held it; an age not known stays not known', async () => {
    const s = setup();
    s.away(B);
    await s.relay.message(message({ num: 1, ageMs: 1_000 }), 'GW-A');
    await s.relay.message(message({ num: 2, ageMs: undefined }), 'GW-A');
    s.c.t += 5_000;
    s.back(B);
    await s.relay.flush(B);
    const out = s.sent.map((m) => (m.out as { peerMessage: { ageMs?: number } }).peerMessage);
    expect(out[0]).toHaveProperty('ageMs', 6_000);
    expect(out[1]).not.toHaveProperty('ageMs');
  });

  it('is dropped when its age reached its life: the QoS 1 sender is told', async () => {
    const s = setup();
    await s.relay.message(message({ ageMs: LIFE }), 'GW-A');
    expect(s.sent).toEqual([NOT_DELIVERED]);
    expect(s.logs[0]).toMatch(/drop peer message 0x0123 to 0x0456 #7 .*its life is over/);

    const q0 = setup();
    await q0.relay.message(message({ ageMs: LIFE, qos: 0 }), 'GW-A');
    expect(q0.sent).toEqual([]);
    expect(q0.logs).toHaveLength(1);
  });

  it('is dropped while held when its life is over, counted from arrival when its age is not known', async () => {
    const s = setup();
    s.away(B);
    await s.relay.message(message({ ageMs: undefined, lifeMs: 10_000 }), 'GW-A');
    s.c.t += 9_999;
    await s.relay.sweep();
    expect(s.sent).toEqual([]);
    s.c.t += 1;
    await s.relay.sweep();
    expect(s.sent).toEqual([
      { code: 'GW-A', out: { peerWord: { ...NOT_DELIVERED.out.peerWord, lifeMs: 10_000 } } },
    ]);
    s.back(B);
    await s.relay.flush(B);
    expect(s.sent).toHaveLength(1); // nothing left for B
  });

  it('to a destination nobody serves: the QoS 1 sender is told, QoS 0 dropped', async () => {
    const s = setup();
    await s.relay.message(message({ toLongRdId: 0x0999 }), 'GW-A');
    expect(s.sent).toEqual([NOT_DELIVERED]);
    expect(s.logs[0]).toMatch(/destination is unknown/);
    const q0 = setup();
    await q0.relay.message(message({ toLongRdId: 0x0999, qos: 0 }), 'GW-A');
    expect(q0.sent).toEqual([]);
  });

  it(`pushes the oldest out when ${PEER_HOLD_MAX} are held: its sender is told`, async () => {
    const s = setup();
    s.away(B);
    for (let num = 0; num <= PEER_HOLD_MAX; num++) {
      await s.relay.message(message({ num }), 'GW-A');
    }
    expect(s.sent).toEqual([
      { code: 'GW-A', out: { peerWord: { ...NOT_DELIVERED.out.peerWord, num: 0 } } },
    ]);
    expect(s.logs[0]).toMatch(/#0 .*hold for GW-B is full/);
    s.back(B);
    await s.relay.flush(B);
    const nums = s.sent
      .slice(1)
      .map((m) => (m.out as { peerMessage: { num: number } }).peerMessage.num);
    expect(nums).toEqual(Array.from({ length: PEER_HOLD_MAX }, (_, i) => i + 1));
  });

  it('held for a gateway that was removed is dropped at its flush', async () => {
    const s = setup();
    s.away(B);
    await s.relay.message(message(), 'GW-A');
    s.removed.add(B);
    await s.relay.flush(B);
    expect(s.sent).toEqual([NOT_DELIVERED]);
    expect(s.logs[0]).toMatch(/gateway was removed/);
  });
});

describe('the word on a message', () => {
  it('goes to the gateway that serves the message’s sender', async () => {
    const s = setup();
    await s.relay.word(word(), 'GW-B');
    expect(s.sent).toEqual([
      {
        code: 'GW-A',
        out: { peerWord: { toLongRdId: SENDER, num: 7, delivered: true, lifeMs: LIFE } },
      },
    ]);
  });

  it('for a sender nobody serves is dropped', async () => {
    const s = setup();
    await s.relay.word(word({ toLongRdId: 0x0999 }), 'GW-B');
    expect(s.sent).toEqual([]);
    expect(s.logs[0]).toMatch(
      /drop peer word for 0x0999 #7 \(delivered\) from GW-B: the node is unknown/,
    );
  });

  it('is held while that gateway is away, with what is left of its life', async () => {
    const s = setup();
    s.away(A);
    await s.relay.word(word(), 'GW-B');
    s.c.t += 20_000;
    s.back(A);
    await s.relay.flush(A);
    expect(s.sent).toEqual([
      {
        code: 'GW-A',
        out: { peerWord: { toLongRdId: SENDER, num: 7, delivered: true, lifeMs: 40_000 } },
      },
    ]);
  });

  it('is dropped when its life is over, nobody told', async () => {
    const s = setup();
    s.away(A);
    await s.relay.word(word({ lifeMs: 1_000 }), 'GW-B');
    s.c.t += 1_000;
    await s.relay.sweep();
    s.back(A);
    await s.relay.flush(A);
    expect(s.sent).toEqual([]);
    expect(s.logs).toHaveLength(1);
  });
});

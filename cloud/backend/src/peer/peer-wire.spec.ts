// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { parseTopic, topics } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it } from 'vitest';

// Node to node under different gateways (rule D2, doc/cloud/peer.org): what
// a gateway publishes on tb/<gw>/gw/peer, what the cloud on tb/<gw>/peer/cmd.

// The publisher imports `config/env.ts`, which exits the process on missing
// vars — set them, then load it in `beforeAll`.
let MqttPublisherService: typeof import('../ingress/mqtt-publisher.service.js').MqttPublisherService;

beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ MqttPublisherService } = await import('../ingress/mqtt-publisher.service.js'));
});

const MESSAGE = {
  fromLongRdId: 0x0123,
  toLongRdId: 0x0456,
  endpoint: 0x8001,
  qos: 1,
  num: 7,
  hops: 3,
  ageMs: 1_250,
  lifeMs: 300_000,
  payload: new Uint8Array([0xde, 0xad, 0xbe, 0xef]),
};

describe('a gateway’s peer uplink', () => {
  const topic = parseTopic(topics.gatewayPeer('GW-01'))!;

  it('has its topic; the cloud’s downlink topic is none of the uplinks', () => {
    expect(topics.gatewayPeer('GW-01')).toBe('tb/GW-01/gw/peer');
    expect(topic).toEqual({ root: 'tb', gatewayCode: 'GW-01', kind: 'gw', leaf: 'peer' });
    expect(topics.peerCommand('GW-01')).toBe('tb/GW-01/peer/cmd');
    expect(parseTopic(topics.peerCommand('GW-01'))).toBeNull();
  });

  it('decodes a message as it came, its age when known', () => {
    const d = decodeProtobufUplink(
      topic,
      onrp.cloud.UplinkEnvelope.encode({ peerMessage: MESSAGE }).finish(),
    );
    expect(d.kind).toBe('gw/peer-message');
    expect(d.data).toMatchObject({ ...MESSAGE, payload: expect.any(Uint8Array) });
    expect(Array.from((d.data as { payload: Uint8Array }).payload)).toEqual([
      0xde, 0xad, 0xbe, 0xef,
    ]);

    const { ageMs: _a, ...noAge } = MESSAGE;
    const u = decodeProtobufUplink(
      topic,
      onrp.cloud.UplinkEnvelope.encode({ peerMessage: noAge }).finish(),
    );
    expect(u.data).not.toHaveProperty('ageMs');
    // Known and 0 is not unknown.
    const z = decodeProtobufUplink(
      topic,
      onrp.cloud.UplinkEnvelope.encode({ peerMessage: { ...MESSAGE, ageMs: 0 } }).finish(),
    );
    expect(z.data).toHaveProperty('ageMs', 0);
  });

  it('decodes a word', () => {
    const word = { toLongRdId: 0x0123, num: 7, delivered: true, lifeMs: 60_000 };
    const d = decodeProtobufUplink(
      topic,
      onrp.cloud.UplinkEnvelope.encode({ peerWord: word }).finish(),
    );
    expect(d).toMatchObject({ kind: 'gw/peer-word', data: word });
  });

  it('refuses another payload and a QoS it does not know', () => {
    const other = onrp.cloud.UplinkEnvelope.encode({ commandResult: { ref: 1 } }).finish();
    expect(() => decodeProtobufUplink(topic, other)).toThrow(/peer_message or peer_word/);
    const qos2 = onrp.cloud.UplinkEnvelope.encode({ peerMessage: { ...MESSAGE, qos: 2 } }).finish();
    expect(() => decodeProtobufUplink(topic, qos2)).toThrow(/qos 2/);
  });
});

describe('the cloud’s peer downlink', () => {
  it('goes on tb/<gw>/peer/cmd, QoS 1, not retained, a DownlinkEnvelope', () => {
    const sent: { topic: string; payload: Buffer; opts: { qos?: number; retain?: boolean } }[] = [];
    const publisher = new MqttPublisherService();
    Object.assign(publisher, {
      client: {
        publish: (topic: string, payload: Buffer, opts: object) =>
          sent.push({ topic, payload, opts }),
      },
    });
    publisher.publishPeer('GW-02', { peerMessage: MESSAGE });
    publisher.publishPeer('GW-01', { peerWord: { toLongRdId: 0x0123, num: 7, lifeMs: 9 } });

    expect(sent.map((s) => s.topic)).toEqual(['tb/GW-02/peer/cmd', 'tb/GW-01/peer/cmd']);
    expect(sent[0]!.opts).toMatchObject({ qos: 1, retain: false });
    const m = onrp.cloud.DownlinkEnvelope.decode(sent[0]!.payload);
    expect(m.payload).toBe('peerMessage');
    expect(m.peerMessage).toMatchObject({ ...MESSAGE, payload: expect.anything() });
    const w = onrp.cloud.DownlinkEnvelope.decode(sent[1]!.payload);
    expect(w.payload).toBe('peerWord');
    expect(w.peerWord).toMatchObject({ toLongRdId: 0x0123, num: 7, delivered: false, lifeMs: 9 });
  });
});

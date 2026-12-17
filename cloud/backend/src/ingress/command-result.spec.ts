// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { appTopics, parseTopic, topics } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it } from 'vitest';
import { packetProps } from './packet-props.js';

// What became of a confirmed message to a node: the reference in the
// DeviceCommandFrame, the gateway's DeviceCommandResult on
// tb/<gw>/dev/<eui64>/sent, the word to the app's backend on app/<eui64>/sent.

const EUI = '128567378726f2b2';

// The services import `config/env.ts`, which exits the process on missing
// vars — set them, then load them in `beforeAll`.
let MqttPublisherService: typeof import('./mqtt-publisher.service.js').MqttPublisherService;
let CommandResultService: typeof import('./command-result.service.js').CommandResultService;

beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ MqttPublisherService } = await import('./mqtt-publisher.service.js'));
  ({ CommandResultService } = await import('./command-result.service.js'));
});

interface Sent {
  topic: string;
  payload: Buffer | string;
  opts: { qos?: number; properties?: { correlationData?: Buffer } };
}

// A publisher with a fake MQTT client that records what it is handed, and
// the results' service on it.
function setup() {
  const sent: Sent[] = [];
  const publisher = new MqttPublisherService();
  Object.assign(publisher, {
    client: {
      publish: (topic: string, payload: Buffer | string, opts: Sent['opts']) =>
        sent.push({ topic, payload, opts }),
    },
  });
  const command = (m: Sent) =>
    onrp.cloud.DownlinkEnvelope.decode(m.payload as Buffer).deviceCommand!;
  return { publisher, results: new CommandResultService(publisher), sent, command };
}

function result(ref: number, delivered: boolean) {
  return { ts: new Date(), ref, delivered };
}

describe('the gateway’s word on a message to a node', () => {
  it('has its topic and decodes to the reference and what became of it', () => {
    const topic = parseTopic(topics.deviceSent('GW-01', EUI))!;
    expect(topic).toMatchObject({ kind: 'dev', gatewayCode: 'GW-01', eui64Hex: EUI, leaf: 'sent' });
    for (const delivered of [true, false]) {
      const d = decodeProtobufUplink(
        topic,
        onrp.cloud.UplinkEnvelope.encode({
          commandResult: { ref: 0xfffffffe, delivered },
        }).finish(),
      );
      expect(d).toMatchObject({ kind: 'dev/sent', data: { ref: 0xfffffffe, delivered } });
      expect(d.link).toBeUndefined(); // not a node's frame
    }
  });

  it('is refused without a reference or with another payload', () => {
    const topic = parseTopic(topics.deviceSent('GW-01', EUI))!;
    const none = onrp.cloud.UplinkEnvelope.encode({ commandResult: { delivered: true } }).finish();
    expect(() => decodeProtobufUplink(topic, none)).toThrow(/command_result/);
    const other = onrp.cloud.UplinkEnvelope.encode({ deviceFrame: {} }).finish();
    expect(() => decodeProtobufUplink(topic, other)).toThrow(/command_result/);
  });
});

describe('a confirmed message to a node carries a reference', () => {
  it('QoS 1: a fresh one each; QoS 0: none', () => {
    const { publisher, sent, command } = setup();
    publisher.publishDeviceCommand('GW-01', EUI, new Uint8Array([1]), 1);
    publisher.publishAppCommand('GW-01', EUI, new Uint8Array([2]), 1);
    publisher.publishDeviceCommand('GW-01', EUI, new Uint8Array([3]));
    publisher.publishAppCommand('GW-01', EUI, new Uint8Array([4]), 0);
    const refs = sent.map((m) => command(m).ref ?? 0);
    expect(refs[0]).toBeGreaterThanOrEqual(1);
    expect(refs[1]).not.toBe(refs[0]);
    expect(refs.slice(2)).toEqual([0, 0]);
    expect(sent.map((m) => command(m).qos ?? 0)).toEqual([1, 1, 0, 0]);
    expect(sent.every((m) => m.topic === `tb/GW-01/dev/${EUI}/cmd`)).toBe(true);
  });
});

describe('what became of a confirmed message to a node', () => {
  it('an app’s message: told on app/<eui64>/sent with its correlation data', () => {
    const { publisher, results, sent, command } = setup();
    publisher.publishAppCommand('GW-01', EUI, new Uint8Array([1]), 1, Buffer.from('order-17'));
    publisher.publishAppCommand('GW-01', EUI, new Uint8Array([2]), 1);
    const [first, second] = sent.map((m) => command(m).ref!);
    sent.length = 0;
    results.onResult('GW-01', EUI, result(first!, true));
    results.onResult('GW-01', EUI, result(second!, false));
    expect(sent).toEqual([
      {
        topic: appTopics.sent(EUI),
        payload: 'delivered',
        opts: { qos: 1, properties: { correlationData: Buffer.from('order-17') } },
      },
      { topic: `app/${EUI}/sent`, payload: 'not delivered', opts: { qos: 1 } },
    ]);
  });

  it('one of the backend’s own commands: nothing to the app’s backend', () => {
    const { publisher, results, sent, command } = setup();
    publisher.publishDeviceCommand('GW-01', EUI, new Uint8Array([1]), 1);
    const ref = command(sent[0]!).ref!;
    sent.length = 0;
    results.onResult('GW-01', EUI, result(ref, true));
    expect(sent).toEqual([]);
    // Taken: the reference is gone.
    expect(publisher.refs.take(ref, EUI, 'GW-01')).toBeNull();
  });

  it('an unknown reference, a second word, another gateway’s word: nothing', () => {
    const { publisher, results, sent, command } = setup();
    publisher.publishAppCommand('GW-01', EUI, new Uint8Array([1]), 1);
    const ref = command(sent[0]!).ref!;
    sent.length = 0;
    results.onResult('GW-01', EUI, result(ref === 5 ? 6 : 5, true));
    results.onResult('GW-02', EUI, result(ref, true));
    expect(sent).toEqual([]);
    results.onResult('GW-01', EUI, result(ref, true));
    results.onResult('GW-01', EUI, result(ref, true));
    expect(sent.map((m) => m.payload)).toEqual(['delivered']);
  });
});

describe('a publish’s MQTT 5 properties', () => {
  it('gives the correlation data, the content type and the fingerprint', () => {
    expect(
      packetProps({
        properties: {
          correlationData: Buffer.from('abc'),
          contentType: 'application/x-protobuf',
          userProperties: { 'cert-fingerprint': ['aa:bb'] },
        },
      }),
    ).toEqual({
      certFingerprint: 'aa:bb',
      contentType: 'application/x-protobuf',
      correlationData: Buffer.from('abc'),
    });
  });

  it('gives none where the sender set none', () => {
    expect(packetProps({})).toEqual({ certFingerprint: null, contentType: null });
    expect(packetProps({ properties: { correlationData: Buffer.alloc(0) } })).toEqual({
      certFingerprint: null,
      contentType: null,
    });
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { parseTopic } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it } from 'vitest';
import { eventTime, lastMessageWay, meshFromContext } from './uplink-raw.js';

// The way of a node's message as its gateway tells it
// (GatewayDeviceFrame.hop_count, mesh_delay_ms), and an event's time.

const EUI = '128567378726f2b2';

function frame(f: onrp.cloud.IGatewayDeviceFrame): Uint8Array {
  return onrp.cloud.UplinkEnvelope.encode({
    ts: { seconds: 1796136000, nanos: 0 },
    gatewayCode: 'GW-01',
    deviceFrame: f,
  }).finish();
}
const sensor = onrp.mesh.Envelope.encode({ onrpSensorReport: { uptimeS: 5 } }).finish();

describe('the way of a node’s message', () => {
  const status = parseTopic(`tb/GW-01/dev/${EUI}/status`)!;
  const app = parseTopic(`tb/GW-01/dev/${EUI}/app`)!;

  it('comes with every frame of a node: hops and delay', () => {
    const d = decodeProtobufUplink(
      status,
      frame({ meshEnvelope: sensor, hopCount: 2, meshDelayMs: 643 }),
    );
    expect(d.kind).toBe('dev/sensor');
    expect(d.link).toEqual({ hopCount: 2, meshDelayMs: 643 });
    const a = decodeProtobufUplink(
      app,
      frame({ appMessage: new Uint8Array([1]), hopCount: 1, meshDelayMs: 0 }),
    );
    // 0 ms is a delay too: told, not absent.
    expect(a.link).toEqual({ hopCount: 1, meshDelayMs: 0 });
  });

  it('is empty from a gateway that tells neither', () => {
    const d = decodeProtobufUplink(status, frame({ meshEnvelope: sensor }));
    expect(d.link).toEqual({});
    expect(lastMessageWay(d.link)).toEqual({ lastHopCount: null, lastDelayMs: null });
    expect(meshFromContext(d.link ?? {})).toMatchObject({ hopCount: null, delayMs: null });
  });

  it('goes to the device and to a status report’s row', () => {
    const link = { hopCount: 3, meshDelayMs: 1250 };
    expect(lastMessageWay(link)).toEqual({ lastHopCount: 3, lastDelayMs: 1250 });
    expect(meshFromContext(link)).toMatchObject({ hopCount: 3, delayMs: 1250 });
    expect(lastMessageWay()).toEqual({ lastHopCount: null, lastDelayMs: null });
  });
});

// `MqttPublisherService` imports `config/env.ts`, which exits the process on
// missing vars — set them, then load it in `beforeAll`.
let MqttPublisherService: typeof import('./mqtt-publisher.service.js').MqttPublisherService;

beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ MqttPublisherService } = await import('./mqtt-publisher.service.js'));
});

describe('a node app’s message to the app’s backend', () => {
  function publisher() {
    const sent: Array<{ topic: string; payload: Buffer; opts: Record<string, unknown> }> = [];
    const svc = new MqttPublisherService();
    Object.assign(svc, {
      client: {
        publish: (topic: string, payload: Buffer, opts: Record<string, unknown>) =>
          sent.push({ topic, payload, opts }),
      },
    });
    return { svc, sent };
  }

  it('carries hops and delay as user properties, the octets untouched', () => {
    const { svc, sent } = publisher();
    svc.publishAppUp(EUI, new Uint8Array([1, 2, 3]), { hopCount: 2, meshDelayMs: 643 });
    expect(sent[0]!.topic).toBe(`app/${EUI}/up`);
    expect(Array.from(sent[0]!.payload)).toEqual([1, 2, 3]);
    expect(sent[0]!.opts).toEqual({
      qos: 1,
      properties: { userProperties: { hops: '2', delay_ms: '643' } },
    });
  });

  it('carries the one that is known alone', () => {
    const { svc, sent } = publisher();
    svc.publishAppUp(EUI, new Uint8Array([1]), { hopCount: 1 });
    svc.publishAppUp(EUI, new Uint8Array([1]), { meshDelayMs: 0 });
    expect(sent.map((m) => m.opts.properties)).toEqual([
      { userProperties: { hops: '1' } },
      { userProperties: { delay_ms: '0' } },
    ]);
  });

  it('carries no property when the gateway told neither', () => {
    const { svc, sent } = publisher();
    svc.publishAppUp(EUI, new Uint8Array([1]), { meshRssiDbm: -60 });
    svc.publishAppUp(EUI, new Uint8Array([1]));
    expect(sent.map((m) => m.opts)).toEqual([{ qos: 1 }, { qos: 1 }]);
  });
});

describe('an event’s time', () => {
  const ts = new Date('2026-12-14T10:00:00Z');

  it('is the frame’s less the age the node gave', () => {
    expect(eventTime({ ts, ageSec: 90, outbox: { epoch: 1, seq: 4 } })).toEqual({
      ts: new Date('2026-12-14T09:58:30Z'),
      timeKnown: true,
    });
    expect(eventTime({ ts, ageSec: 0, outbox: { epoch: 1, seq: 5 } })).toEqual({
      ts,
      timeKnown: true,
    });
  });

  it('is not known without an age (the node restarted): the arrival stands in', () => {
    expect(eventTime({ ts, outbox: { epoch: 1, seq: 6 } })).toEqual({ ts, timeKnown: false });
  });

  it('is the frame’s for an event that is not from an outbox: sent at once', () => {
    expect(eventTime({ ts })).toEqual({ ts, timeKnown: true });
  });
});

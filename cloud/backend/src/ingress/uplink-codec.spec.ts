// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { parseTopic } from '@opennrplus/shared';
import {
  batteryPercentFromMv,
  decodeProtobufUplink,
  isProtobufContentType,
  PROTOBUF_CONTENT_TYPE,
  signalBarsFromRssi,
} from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';

// Build a UplinkEnvelope wrapping a GatewayDeviceFrame carrying a
// OnrpStatusReport. Mirrors what the gateway firmware will publish on
// tb/<gw>/dev/<dev>/status with content-type=application/x-protobuf.
function buildDeviceStatusFrame(opts?: {
  rssiAtGateway?: number;
  hopCount?: number;
  txPowerToParentDbm?: number;
  parentPathLossDb?: number;
  ackBroadcastTxPowerDbm?: number;
}): Uint8Array {
  const report = onrp.mesh.OnrpStatusReport.create({
    uptimeS: 1_234,
    batteryMv: 3316, // L91 curve: 45 % → 50 % on the node's 10 % steps
    rssiDbm: -55,
    meshDepth: 2,
    firmwareVersion: '0.1.0-dev',
    txPowerToParentDbm: opts?.txPowerToParentDbm,
    parentPathLossDb: opts?.parentPathLossDb,
    ackBroadcastTxPowerDbm: opts?.ackBroadcastTxPowerDbm,
  });
  const meshEnv = onrp.mesh.Envelope.create({
    requestId: 0,
    onrpStatusReport: report,
  });
  const meshBytes = onrp.mesh.Envelope.encode(meshEnv).finish();
  const frame = onrp.cloud.GatewayDeviceFrame.create({
    meshEnvelope: meshBytes,
    deviceCode: 'DNR-987412',
    meshRssiDbm: opts?.rssiAtGateway ?? -42,
    meshLqi: 198,
    hopCount: opts?.hopCount ?? 1,
  });
  const env = onrp.cloud.UplinkEnvelope.create({
    ts: { seconds: 1747120800, nanos: 0 },
    gatewayCode: 'GW-EFRDEV',
    deviceFrame: frame,
  });
  return onrp.cloud.UplinkEnvelope.encode(env).finish();
}

describe('isProtobufContentType', () => {
  it('absent or null → false', () => {
    expect(isProtobufContentType(null)).toBe(false);
    expect(isProtobufContentType(undefined)).toBe(false);
    expect(isProtobufContentType('')).toBe(false);
  });
  it('"application/json" → false', () => {
    expect(isProtobufContentType('application/json')).toBe(false);
  });
  it('"application/x-protobuf" → true', () => {
    expect(isProtobufContentType(PROTOBUF_CONTENT_TYPE)).toBe(true);
    expect(isProtobufContentType('application/x-protobuf; type=DownlinkEnvelope')).toBe(true);
  });
  it('unknown content-type → false', () => {
    expect(isProtobufContentType('application/octet-stream')).toBe(false);
  });
});

describe('batteryPercentFromMv (Energizer L91 curve, 10 % steps rounded up)', () => {
  // Reference vectors of the node-side battery_pct_from_mv + battery_sample_for.
  const vectors: Array<[number, number]> = [
    [3600, 100],
    [3450, 100],
    [3449, 100],
    [3424, 90],
    [3410, 80],
    [3402, 70],
    [3360, 60],
    [3316, 50],
    [3260, 50],
    [3204, 50],
    [3100, 30],
    [3032, 20],
    [3000, 20],
    [2900, 10],
    [2800, 10],
    [2600, 10],
    [2579, 10],
    [2578, 0],
    [2400, 0],
    [2000, 0],
  ];
  it.each(vectors)('%i mV → %i %%', (mv, pct) => {
    expect(batteryPercentFromMv(mv)).toBe(pct);
  });
  it('garbage input reads empty, not full', () => {
    expect(batteryPercentFromMv(-5)).toBe(0);
    expect(batteryPercentFromMv(Number.NaN)).toBe(0);
    expect(batteryPercentFromMv(Number.POSITIVE_INFINITY)).toBe(0);
  });
});

describe('signalBarsFromRssi', () => {
  it('-90 dBm or worse → 0 bars', () => {
    expect(signalBarsFromRssi(-90)).toBe(0);
    expect(signalBarsFromRssi(-110)).toBe(0);
  });
  it('-50 dBm or better → 4 bars', () => {
    expect(signalBarsFromRssi(-50)).toBe(4);
    expect(signalBarsFromRssi(-30)).toBe(4);
  });
  it('-70 dBm → 2 bars', () => {
    expect(signalBarsFromRssi(-70)).toBe(2);
  });
});

describe('decodeProtobufUplink — dev/status', () => {
  // The payload carries the serial as a breadcrumb; the topic EUI identifies.
  const topic = parseTopic('tb/GW-EFRDEV/dev/170c32fffe9efa6d/status');
  if (!topic) throw new Error('topic fixture failed to parse');

  it('decodes a typical OnrpStatusReport frame', () => {
    const bytes = buildDeviceStatusFrame();
    const decoded = decodeProtobufUplink(topic, bytes);
    expect(decoded.kind).toBe('dev/status');
    if (decoded.kind !== 'dev/status') return;
    expect(decoded.data.deviceCode).toBe('DNR-987412');
    expect(decoded.data.firmware).toBe('0.1.0-dev');
    expect(decoded.data.battery).toBe(50);
    expect(decoded.data.signal).toBe(4);
    expect(decoded.data.meshDepth).toBe(2);
    expect(decoded.data.ts.toISOString()).toBe('2025-05-13T07:20:00.000Z');
  });

  it('decodes the adaptive TX power toward the parent', () => {
    const bytes = buildDeviceStatusFrame({
      txPowerToParentDbm: 18,
      parentPathLossDb: 112,
      ackBroadcastTxPowerDbm: 20,
    });
    const decoded = decodeProtobufUplink(topic, bytes);
    if (decoded.kind !== 'dev/status') throw new Error('wrong kind');
    expect(decoded.data.txPowerToParentDbm).toBe(18);
    expect(decoded.data.parentPathLossDb).toBe(112);
    expect(decoded.data.ackBroadcastTxPowerDbm).toBe(20);
  });

  it('decodes absent TX powers as 0 dBm', () => {
    const decoded = decodeProtobufUplink(topic, buildDeviceStatusFrame());
    if (decoded.kind !== 'dev/status') throw new Error('wrong kind');
    expect(decoded.data.txPowerToParentDbm).toBe(0);
    expect(decoded.data.ackBroadcastTxPowerDbm).toBe(0);
  });

  it('sends no TX power bytes for a node at the 0 dBm floor', () => {
    // 0 dBm costs no bytes on air.
    const base = {
      uptimeS: 1_234,
      batteryMv: 2600,
      firmwareVersion: '0.1.0-dev',
    };
    const atFloor = { ...base, txPowerToParentDbm: 0, ackBroadcastTxPowerDbm: 0 };
    expect(Array.from(onrp.mesh.OnrpStatusReport.encode(atFloor).finish())).toEqual(
      Array.from(onrp.mesh.OnrpStatusReport.encode(base).finish()),
    );
  });

  it('surfaces gateway-added link context', () => {
    const bytes = buildDeviceStatusFrame({ rssiAtGateway: -67, hopCount: 3 });
    const decoded = decodeProtobufUplink(topic, bytes);
    if (decoded.kind !== 'dev/status') throw new Error('wrong kind');
    expect(decoded.data.gatewayContext.meshRssiDbm).toBe(-67);
    expect(decoded.data.gatewayContext.hopCount).toBe(3);
    expect(decoded.data.gatewayContext.meshLqi).toBe(198);
  });
});

/** A node's Envelope in a GatewayDeviceFrame, as the gateway forwards it. */
function frameOf(mesh: onrp.mesh.IEnvelope): Uint8Array {
  return onrp.cloud.UplinkEnvelope.encode({
    ts: { seconds: 1796136000, nanos: 0 },
    gatewayCode: 'GW-01',
    deviceFrame: { meshEnvelope: onrp.mesh.Envelope.encode(mesh).finish() },
  }).finish();
}

describe('decodeProtobufUplink — the demo node (plan 5.4)', () => {
  const status = parseTopic('tb/GW-01/dev/128567378726f2b2/status')!;
  const event = parseTopic('tb/GW-01/dev/128567378726f2b2/event')!;

  it('decodes a sensor report on the status axis, a value not read left out', () => {
    const d = decodeProtobufUplink(
      status,
      frameOf({
        onrpSensorReport: {
          temperatureCc: -125,
          humidityCpct: 4512,
          pressurePa: 96500,
          batteryMv: 3912,
          charging: false,
          uptimeS: 77,
        },
      }),
    );
    expect(d.kind).toBe('dev/sensor');
    expect(d.data).toMatchObject({
      temperatureCc: -125,
      humidityCpct: 4512,
      pressurePa: 96500,
      batteryMv: 3912,
      charging: false,
      uptimeSec: 77,
    });
    expect('gasOhm' in d.data).toBe(false);
  });

  it('decodes a button and a motion event', () => {
    for (const [kind, name] of [
      [onrp.mesh.OnrpNodeEvent.Kind.KIND_BUTTON, 'button'],
      [onrp.mesh.OnrpNodeEvent.Kind.KIND_MOTION, 'motion'],
    ] as const) {
      const d = decodeProtobufUplink(event, frameOf({ onrpNodeEvent: { kind, uptimeS: 9 } }));
      expect(d).toMatchObject({ kind: 'dev/node-event', data: { kind: name, uptimeSec: 9 } });
    }
  });

  it('decodes an event from the outbox: its ring, its number, its age', () => {
    const d = decodeProtobufUplink(
      event,
      frameOf({
        onrpNodeEvent: {
          kind: onrp.mesh.OnrpNodeEvent.Kind.KIND_BUTTON,
          uptimeS: 100,
          outboxEpoch: 0xdeadbeef,
          seq: 7,
          ageS: 42,
        },
      }),
    );
    expect(d).toMatchObject({
      kind: 'dev/node-event',
      data: { kind: 'button', outbox: { epoch: 0xdeadbeef, seq: 7 }, ageSec: 42 },
    });
    // Without the numbers: not from an outbox, no age known.
    const plain = decodeProtobufUplink(
      event,
      frameOf({ onrpNodeEvent: { kind: onrp.mesh.OnrpNodeEvent.Kind.KIND_MOTION } }),
    );
    expect(plain.kind === 'dev/node-event' && plain.data.outbox).toBeUndefined();
    expect(plain.kind === 'dev/node-event' && plain.data.ageSec).toBeUndefined();
  });

  it('refuses an event of an unknown kind and a status frame on the event axis', () => {
    expect(() => decodeProtobufUplink(event, frameOf({ onrpNodeEvent: { kind: 0 } }))).toThrow(
      /kind/,
    );
    expect(() => decodeProtobufUplink(event, buildDeviceStatusFrame())).toThrow(/onrp_node_event/);
  });
});

describe('decodeProtobufUplink — gw/status', () => {
  const topic = parseTopic('tb/GW-EFRDEV/gw/status');
  if (!topic) throw new Error('topic fixture failed to parse');

  it('decodes gateway-self status', () => {
    const env = onrp.cloud.UplinkEnvelope.create({
      ts: { seconds: 1747120800, nanos: 0 },
      gatewayCode: 'GW-EFRDEV',
      gatewayStatus: onrp.cloud.GatewayStatus.create({
        firmware: '0.1.0-dev',
        uptimeSec: 229,
        nodeCount: 0,
        meshDepth: 0,
        region: 'dev',
        hwModel: 4,
      }),
    });
    const bytes = onrp.cloud.UplinkEnvelope.encode(env).finish();
    const decoded = decodeProtobufUplink(topic, bytes);
    expect(decoded.kind).toBe('gw/status');
    if (decoded.kind !== 'gw/status') return;
    expect(decoded.data.firmware).toBe('0.1.0-dev');
    expect(decoded.data.region).toBe('dev');
    expect(decoded.data.uptimeSec).toBe(229);
    expect(decoded.data.hwModel).toBe(4);
  });

  it('defaults hw_model to 0 when the gateway omits it (older firmware)', () => {
    const env = onrp.cloud.UplinkEnvelope.create({
      ts: { seconds: 1747120800, nanos: 0 },
      gatewayCode: 'GW-EFRDEV',
      gatewayStatus: onrp.cloud.GatewayStatus.create({ firmware: '0.0.9', uptimeSec: 1 }),
    });
    const decoded = decodeProtobufUplink(topic, onrp.cloud.UplinkEnvelope.encode(env).finish());
    expect(decoded.kind).toBe('gw/status');
    if (decoded.kind !== 'gw/status') return;
    expect(decoded.data.hwModel).toBe(0);
  });

  it('throws when topic and payload axis disagree', () => {
    const env = onrp.cloud.UplinkEnvelope.create({
      ts: { seconds: 1747120800 },
      gatewayCode: 'GW-EFRDEV',
      // wrong payload variant for gw/status topic
      gatewayEvent: onrp.cloud.GatewayEvent.create({
        type: onrp.cloud.GatewayEvent.Type.TYPE_BOOT,
      }),
    });
    const bytes = onrp.cloud.UplinkEnvelope.encode(env).finish();
    expect(() => decodeProtobufUplink(topic, bytes)).toThrow(/expected gateway_status/);
  });
});

describe('decodeProtobufUplink — gw/event', () => {
  const topic = parseTopic('tb/GW-EFRDEV/gw/event');
  if (!topic) throw new Error('topic fixture failed to parse');

  it('rejects TYPE_UNSPECIFIED (proto3 zero-value must not be on the wire)', () => {
    const env = onrp.cloud.UplinkEnvelope.create({
      ts: { seconds: 1747120800 },
      gatewayCode: 'GW-EFRDEV',
      gatewayEvent: onrp.cloud.GatewayEvent.create({
        type: onrp.cloud.GatewayEvent.Type.TYPE_UNSPECIFIED,
      }),
    });
    const bytes = onrp.cloud.UplinkEnvelope.encode(env).finish();
    expect(() => decodeProtobufUplink(topic, bytes)).toThrow(/TYPE_UNSPECIFIED/);
  });

  it('decodes a TYPE_BOOT event', () => {
    const env = onrp.cloud.UplinkEnvelope.create({
      ts: { seconds: 1747120800 },
      gatewayCode: 'GW-EFRDEV',
      gatewayEvent: onrp.cloud.GatewayEvent.create({
        type: onrp.cloud.GatewayEvent.Type.TYPE_BOOT,
      }),
    });
    const bytes = onrp.cloud.UplinkEnvelope.encode(env).finish();
    const decoded = decodeProtobufUplink(topic, bytes);
    expect(decoded.kind).toBe('gw/event');
    if (decoded.kind !== 'gw/event') return;
    expect(decoded.data.type).toBe('boot');
  });
});

describe('JSON ↔ protobuf shape equivalence', () => {
  // Handlers see only the post-decode shape: battery_mv / rssi map to the
  // same % / bars the JSON shape had.
  it('dev/status: battery_mv→%, rssi→bars produce identical handler shape', () => {
    const topic = parseTopic('tb/GW-EFRDEV/dev/170c32fffe9efa6d/status');
    if (!topic) throw new Error('topic fixture failed to parse');
    const bytes = buildDeviceStatusFrame();
    const fromProto = decodeProtobufUplink(topic, bytes);
    if (fromProto.kind !== 'dev/status') throw new Error('wrong kind');
    const jsonShape = {
      battery: 50,
      signal: 4,
      firmware: '0.1.0-dev',
      meshDepth: 2,
      deviceCode: 'DNR-987412',
    };
    expect(fromProto.data.battery).toBe(jsonShape.battery);
    expect(fromProto.data.signal).toBe(jsonShape.signal);
    expect(fromProto.data.firmware).toBe(jsonShape.firmware);
    expect(fromProto.data.meshDepth).toBe(jsonShape.meshDepth);
    expect(fromProto.data.deviceCode).toBe(jsonShape.deviceCode);
  });
});

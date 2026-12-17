// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { parseTopic } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';

// The demo node's uplinks (sensor report, button and motion events), as
// decodeProtobufUplink takes them; the other uplinks: uplink-codec.spec.ts.

/** A node's Envelope in a GatewayDeviceFrame, as the gateway forwards it. */
function frameOf(mesh: onrp.mesh.IEnvelope): Uint8Array {
  return onrp.cloud.UplinkEnvelope.encode({
    ts: { seconds: 1796136000, nanos: 0 },
    gatewayCode: 'GW-01',
    deviceFrame: { meshEnvelope: onrp.mesh.Envelope.encode(mesh).finish() },
  }).finish();
}

describe('decodeProtobufUplink — the demo node', () => {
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
    const statusFrame = frameOf({ onrpStatusReport: { uptimeS: 1, batteryMv: 3316 } });
    expect(() => decodeProtobufUplink(event, statusFrame)).toThrow(/onrp_node_event/);
  });
});

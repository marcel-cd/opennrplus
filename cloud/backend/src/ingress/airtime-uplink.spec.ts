// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { parseTopic } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';

// The gateway's airtime policies in its gw/status (plan 4.7).
describe('decodeProtobufUplink — gw/status airtime', () => {
  const topic = parseTopic('tb/GW-EFRDEV/gw/status');
  if (!topic) throw new Error('topic fixture failed to parse');

  it('decodes the airtime policies when the status carries them (plan 4.7)', () => {
    const env = onrp.cloud.UplinkEnvelope.create({
      ts: { seconds: 1747120800, nanos: 0 },
      gatewayCode: 'GW-EFRDEV',
      gatewayStatus: onrp.cloud.GatewayStatus.create({
        firmware: '0.1.0-dev',
        airtime: {
          policies: [
            {
              name: 'default',
              label: 'Default',
              tunable: 15,
              repetition: 100,
              length: 2,
              listenEvery: 1,
            },
            {
              id: 3,
              name: 'listening',
              label: 'Always listening',
              tunable: 2,
              length: 2,
              listenEvery: 1,
              alwaysListen: true,
            },
          ],
        },
      }),
    });
    const decoded = decodeProtobufUplink(topic, onrp.cloud.UplinkEnvelope.encode(env).finish());
    if (decoded.kind !== 'gw/status') throw new Error(decoded.kind);
    expect(decoded.data.airtime).toEqual([
      {
        id: 0,
        name: 'default',
        label: 'Default',
        tunable: 15,
        repetition: 100,
        length: 2,
        listenEvery: 1,
        alwaysListen: false,
      },
      {
        id: 3,
        name: 'listening',
        label: 'Always listening',
        tunable: 2,
        repetition: 0,
        length: 2,
        listenEvery: 1,
        alwaysListen: true,
      },
    ]);
    const plain = onrp.cloud.UplinkEnvelope.create({
      ts: { seconds: 1747120800, nanos: 0 },
      gatewayStatus: onrp.cloud.GatewayStatus.create({ firmware: '0.1.0-dev' }),
    });
    const without = decodeProtobufUplink(topic, onrp.cloud.UplinkEnvelope.encode(plain).finish());
    if (without.kind !== 'gw/status') throw new Error(without.kind);
    expect(without.data.airtime).toBeUndefined();
  });
});

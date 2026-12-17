// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { appTopics, parseAppDown, parseTopic, topics } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';

// A node app's own messages (doc/cloud/app-messages.org): the gateway's
// frame on tb/<gw>/dev/<eui64>/app, the backend's topics app/<eui64>/....

const EUI = '128567378726f2b2';

describe('a node app’s own messages', () => {
  it('takes the gateway’s app topic and decodes its octets as they came', () => {
    const topic = parseTopic(topics.deviceApp('GW-01', EUI));
    expect(topic).toMatchObject({ kind: 'dev', eui64Hex: EUI, leaf: 'app' });
    const payload = onrp.cloud.UplinkEnvelope.encode({
      ts: { seconds: 1796136000, nanos: 0 },
      gatewayCode: 'GW-01',
      deviceFrame: { appMessage: new Uint8Array([1, 0, 0, 0]) },
    }).finish();
    const d = decodeProtobufUplink(topic!, payload);
    expect(d.kind).toBe('dev/app');
    expect(Array.from((d.data as { message: Uint8Array }).message)).toEqual([1, 0, 0, 0]);
  });

  it('refuses an app frame without a message', () => {
    const topic = parseTopic(topics.deviceApp('GW-01', EUI))!;
    const payload = onrp.cloud.UplinkEnvelope.encode({ deviceFrame: {} }).finish();
    expect(() => decodeProtobufUplink(topic, payload)).toThrow(/app_message/);
  });

  it('names the backend’s topics by the node alone', () => {
    expect(appTopics.up(EUI)).toBe(`app/${EUI}/up`);
    expect(parseAppDown(appTopics.down(EUI))).toBe(EUI);
    expect(parseAppDown(appTopics.up(EUI))).toBeNull();
    expect(parseAppDown('app/XYZ/down')).toBeNull();
    expect(parseTopic(appTopics.down(EUI))).toBeNull(); // not a gateway's
  });

  it('puts the backend’s message for the node into the command frame', () => {
    const bytes = onrp.cloud.DownlinkEnvelope.encode({
      deviceCommand: {
        targetEui64: Buffer.from(EUI, 'hex'),
        appMessage: new Uint8Array([0x2a]),
        qos: 1,
      },
    }).finish();
    const back = onrp.cloud.DownlinkEnvelope.decode(bytes).deviceCommand!;
    expect(Array.from(back.appMessage ?? [])).toEqual([0x2a]);
    expect(back.meshEnvelope?.length ?? 0).toBe(0);
    expect(back.qos).toBe(1);
  });
});

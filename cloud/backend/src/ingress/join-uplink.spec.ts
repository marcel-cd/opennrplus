// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { JoinLogUplink, JoinNodeUplink, parseTopic } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';
import { decodedToRaw } from './uplink-raw.js';

const topic = parseTopic('tb/GW-01/gw/join');
const ts = { seconds: 1_796_136_000, nanos: 0 };
const eui64 = Buffer.from('128567378726f2b2', 'hex');
const key = Buffer.alloc(64, 0xab);

function encode(payload: onrp.cloud.IUplinkEnvelope): Uint8Array {
  return onrp.cloud.UplinkEnvelope.encode({ ts, gatewayCode: 'GW-01', ...payload }).finish();
}

describe('tb/<gw>/gw/join (plan 3.4b)', () => {
  it('parses as a gateway topic', () => {
    expect(topic).toMatchObject({ kind: 'gw', leaf: 'join', gatewayCode: 'GW-01' });
  });

  it('decodes a JoinNode and validates it', () => {
    const d = decodeProtobufUplink(
      topic!,
      encode({
        joinNode: {
          change: onrp.cloud.JoinNode.Change.CHANGE_ADMITTED,
          eui64,
          publicKey: key,
          longRdId: 0x0102,
          hwModel: 64,
          how: onrp.cloud.JoinNode.How.HOW_LOCAL,
        },
      }),
    );
    expect(d.kind).toBe('gw/join-node');
    const v = JoinNodeUplink.parse(decodedToRaw(d));
    expect(v).toMatchObject({
      change: 'admitted',
      eui64Hex: '128567378726f2b2',
      publicKeyHex: 'ab'.repeat(64),
      longRdId: 0x0102,
      hwModel: 64,
      how: 'local',
    });
  });

  it('decodes a removal without a key', () => {
    const d = decodeProtobufUplink(
      topic!,
      encode({
        joinNode: { change: onrp.cloud.JoinNode.Change.CHANGE_REMOVED, eui64, longRdId: 0x0102 },
      }),
    );
    const v = JoinNodeUplink.parse(decodedToRaw(d));
    expect(v.change).toBe('removed');
    expect(v.publicKeyHex).toBeUndefined();
    expect(v.how).toBeUndefined();
  });

  it('decodes JoinLogEntry, refused and a window event', () => {
    const refused = JoinLogUplink.parse(
      decodedToRaw(
        decodeProtobufUplink(
          topic!,
          encode({
            joinLog: {
              seq: 7,
              t: 1_796_135_900,
              event: onrp.cloud.JoinLogEntry.Event.EVENT_REFUSED,
              eui64,
              detail: 2,
              reason: 'joining closed',
            },
          }),
        ),
      ),
    );
    expect(refused).toMatchObject({
      seq: 7,
      event: 'refused',
      eui64Hex: '128567378726f2b2',
      detail: 2,
      reason: 'joining closed',
    });
    const open = JoinLogUplink.parse(
      decodedToRaw(
        decodeProtobufUplink(
          topic!,
          encode({
            joinLog: {
              seq: 0,
              t: 98,
              event: onrp.cloud.JoinLogEntry.Event.EVENT_WINDOW_OPEN,
              detail: 120,
            },
          }),
        ),
      ),
    );
    expect(open).toMatchObject({ seq: 0, t: 98, event: 'window_open', detail: 120 });
    expect(open.eui64Hex).toBeUndefined();
  });

  it('refuses an unknown change and an empty frame', () => {
    expect(() =>
      decodeProtobufUplink(topic!, encode({ joinNode: { change: 0, eui64, longRdId: 1 } })),
    ).toThrow(/change/);
    expect(() => decodeProtobufUplink(topic!, encode({}))).toThrow(/join_node or join_log/);
  });
});

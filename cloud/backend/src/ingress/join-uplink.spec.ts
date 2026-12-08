// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { GatewayStatusUplink, JoinLogUplink, JoinNodeUplink, parseTopic } from '@opennrplus/shared';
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

  it('decodes a pending node with its key (plan 3.4d2)', () => {
    const v = JoinNodeUplink.parse(
      decodedToRaw(
        decodeProtobufUplink(
          topic!,
          encode({
            joinNode: {
              change: onrp.cloud.JoinNode.Change.CHANGE_PENDING,
              eui64,
              publicKey: key,
              hwModel: 64,
            },
          }),
        ),
      ),
    );
    expect(v).toMatchObject({ change: 'pending', publicKeyHex: 'ab'.repeat(64), longRdId: 0 });
  });

  it('tells a Remote window from a Local one, -1 until closed', () => {
    const open = JoinLogUplink.parse(
      decodedToRaw(
        decodeProtobufUplink(
          topic!,
          encode({
            joinLog: {
              seq: 30,
              t: 1_796_136_000,
              event: onrp.cloud.JoinLogEntry.Event.EVENT_WINDOW_OPEN,
              detail: -1,
              how: onrp.cloud.JoinNode.How.HOW_REMOTE,
            },
          }),
        ),
      ),
    );
    expect(open).toMatchObject({ event: 'window_open', detail: -1, how: 'remote' });
  });

  it("decodes the gateway status's joining, 0xFFFFFFFF as -1", () => {
    const status = (joiningLeftS: number, joiningHow: number) =>
      GatewayStatusUplink.parse(
        decodedToRaw(
          decodeProtobufUplink(
            parseTopic('tb/GW-01/gw/status')!,
            onrp.cloud.UplinkEnvelope.encode({
              ts,
              gatewayCode: 'GW-01',
              gatewayStatus: { firmware: '0.1.0', joiningLeftS, joiningHow },
            }).finish(),
          ),
        ),
      );
    expect(status(0xffffffff, onrp.cloud.JoinNode.How.HOW_REMOTE)).toMatchObject({
      joiningLeftSec: -1,
      joiningHow: 'remote',
    });
    const closed = status(0, 0);
    expect(closed.joiningLeftSec).toBe(0);
    expect(closed.joiningHow).toBeUndefined();
  });

  it('decodes a join record with its report, and a gateway’s question (plan 2.9)', () => {
    const joinRecord = Buffer.alloc(128, 0x5a);
    const parse = (joinNode: onrp.cloud.IJoinNode) =>
      JoinNodeUplink.parse(decodedToRaw(decodeProtobufUplink(topic!, encode({ joinNode }))));
    const moved = parse({
      change: onrp.cloud.JoinNode.Change.CHANGE_RECORD,
      eui64,
      longRdId: 0x0102,
      joinRecord,
    });
    expect(moved).toMatchObject({ change: 'record', joinRecordHex: '5a'.repeat(128) });
    const need = parse({ change: onrp.cloud.JoinNode.Change.CHANGE_NEED, eui64, longRdId: 0x0102 });
    expect(need).toMatchObject({ change: 'need', eui64Hex: '128567378726f2b2', longRdId: 0x0102 });
    expect(need.joinRecordHex).toBeUndefined();
  });

  it('refuses a record over 128 octets without repeating it', () => {
    const tooLong = Buffer.alloc(129, 0x5a);
    const v = JoinNodeUplink.safeParse(
      decodedToRaw(
        decodeProtobufUplink(
          topic!,
          encode({
            joinNode: {
              change: onrp.cloud.JoinNode.Change.CHANGE_RECORD,
              eui64,
              joinRecord: tooLong,
            },
          }),
        ),
      ),
    );
    expect(v.success).toBe(false);
    // The ingress logs this message: the record's octets must not be in it.
    expect(v.error?.message).not.toContain('5a5a');
  });

  it('refuses an unknown change and an empty frame', () => {
    expect(() =>
      decodeProtobufUplink(topic!, encode({ joinNode: { change: 0, eui64, longRdId: 1 } })),
    ).toThrow(/change/);
    expect(() => decodeProtobufUplink(topic!, encode({}))).toThrow(/join_node or join_log/);
  });
});

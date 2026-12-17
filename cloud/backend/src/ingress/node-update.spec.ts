// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { NodeUpdateUplink, parseTopic } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';
import { decodedToRaw } from './uplink-raw.js';

const State = onrp.cloud.NodeUpdateReport.State;

/** A node's update report as the gateway's host publishes it. */
function reportOf(r: onrp.cloud.INodeUpdateReport): Uint8Array {
  return onrp.cloud.UplinkEnvelope.encode({
    ts: { seconds: 1796136000, nanos: 0 },
    gatewayCode: 'GW-01',
    nodeUpdate: r,
  }).finish();
}

describe("a node's update report", () => {
  const topic = parseTopic('tb/GW-01/dev/128567378726f2b2/update')!;
  const read = (r: onrp.cloud.INodeUpdateReport) =>
    NodeUpdateUplink.parse(decodedToRaw(decodeProtobufUplink(topic, reportOf(r))));

  it("says the file's header is read: another product's file, passed on", () => {
    const v = read({
      processId: 4,
      imageId: 0x760f,
      state: State.RECEIVING,
      percent: 30,
      headerRead: true,
    });
    expect(v).toMatchObject({
      processId: 4,
      imageId: 0x760f,
      state: 'receiving',
      percent: 30,
      forThisNode: false,
      headerRead: true,
    });
  });

  it('reads a report of a node that does not say it as header not read', () => {
    const v = read({
      processId: 4,
      imageId: 1,
      state: State.HAS_FILE,
      percent: 100,
      forThisNode: true,
    });
    expect(v).toMatchObject({ state: 'has_file', forThisNode: true, headerRead: false });
  });

  it('takes "not in it"', () => {
    expect(read({ processId: 4, imageId: 1, state: State.NOT_IN_IT, headerRead: true }).state).toBe(
      'not_in',
    );
  });
});

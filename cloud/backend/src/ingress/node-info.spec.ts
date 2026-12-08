// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { NodeInfoUplink, parseTopic } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';
import { decodedToRaw } from './uplink-raw.js';

/** A node's Envelope in a GatewayDeviceFrame, as the gateway forwards it. */
function frameOf(mesh: onrp.mesh.IEnvelope): Uint8Array {
  return onrp.cloud.UplinkEnvelope.encode({
    ts: { seconds: 1796136000, nanos: 0 },
    gatewayCode: 'GW-01',
    deviceFrame: { meshEnvelope: onrp.mesh.Envelope.encode(mesh).finish() },
  }).finish();
}

describe('a node info (plan 7.1a)', () => {
  const status = parseTopic('tb/GW-01/dev/128567378726f2b2/status')!;

  it('decodes model, firmware and build on the status axis', () => {
    const d = decodeProtobufUplink(
      status,
      frameOf({ onrpNodeInfo: { hwModel: 65, firmware: '0.1.0+0', build: '1a12a63-dirty' } }),
    );
    expect(d.kind).toBe('dev/info');
    const v = NodeInfoUplink.parse(decodedToRaw(d));
    expect(v).toMatchObject({ hwModel: 65, firmware: '0.1.0+0', build: '1a12a63-dirty' });
  });

  it('takes one without a build; refuses one without a firmware', () => {
    const noBuild = decodeProtobufUplink(
      status,
      frameOf({ onrpNodeInfo: { hwModel: 64, firmware: '1.2.3+4' } }),
    );
    expect(NodeInfoUplink.parse(decodedToRaw(noBuild)).build).toBeUndefined();
    const noFw = decodeProtobufUplink(status, frameOf({ onrpNodeInfo: { hwModel: 64 } }));
    expect(NodeInfoUplink.safeParse(decodedToRaw(noFw)).success).toBe(false);
  });
});

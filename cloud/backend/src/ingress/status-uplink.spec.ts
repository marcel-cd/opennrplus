// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { DeviceStatusUplink } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it } from 'vitest';

// The service imports `config/env.ts`, which exits on missing vars.
let decodedToRaw: typeof import('./mqtt-ingress.service.js').decodedToRaw;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ decodedToRaw } = await import('./mqtt-ingress.service.js'));
});

// Adaptive TX power of a node near the coverage edge.
const LINK = { txPowerToParentDbm: 18, parentPathLossDb: 112, ackBroadcastTxPowerDbm: 20 };

function uplink(mesh: onrp.mesh.IEnvelope): Uint8Array {
  return onrp.cloud.UplinkEnvelope.encode({
    ts: { seconds: 1747120800, nanos: 0 },
    gatewayCode: 'GW-EFRDEV',
    deviceFrame: { meshEnvelope: onrp.mesh.Envelope.encode(mesh).finish() },
  }).finish();
}

const topic = (leaf: 'status') =>
  ({ kind: 'dev', gatewayCode: 'GW-EFRDEV', eui64Hex: '0011223344556677', leaf }) as never;

function statusFrame(link?: typeof LINK): Uint8Array {
  return uplink({
    requestId: 0,
    onrpStatusReport: {
      uptimeS: 1,
      batteryMv: 2600,
      rssiDbm: -55,
      firmwareVersion: '0.1.0-dev',
      meshDepth: 1,
      ...link,
    },
  });
}

describe('dev/status protobuf → DeviceStatusUplink', () => {
  it('keeps battery, signal, firmware and depth', () => {
    const decoded = decodeProtobufUplink(topic('status'), statusFrame());
    const parsed = DeviceStatusUplink.parse(decodedToRaw(decoded));
    expect(parsed).toMatchObject({ signal: 4, firmware: '0.1.0-dev', meshDepth: 1 });
    expect(parsed.battery).toBeGreaterThanOrEqual(0);
  });

  it('keeps the adaptive TX power toward the parent', () => {
    const decoded = decodeProtobufUplink(topic('status'), statusFrame(LINK));
    const parsed = DeviceStatusUplink.parse(decodedToRaw(decoded));
    expect(parsed).toMatchObject(LINK);
  });

  it('reads absent TX powers as 0 dBm', () => {
    const decoded = decodeProtobufUplink(topic('status'), statusFrame());
    const parsed = DeviceStatusUplink.parse(decodedToRaw(decoded));
    expect(parsed.txPowerToParentDbm).toBe(0);
    expect(parsed.ackBroadcastTxPowerDbm).toBe(0);
  });
});

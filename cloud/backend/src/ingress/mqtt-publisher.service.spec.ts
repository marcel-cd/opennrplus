// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it } from 'vitest';

describe('DownlinkEnvelope variants', () => {
  it('devices_roster + device_joined round-trip', () => {
    const roster = onrp.cloud.DownlinkEnvelope.decode(
      onrp.cloud.DownlinkEnvelope.encode({
        devicesRoster: {
          tenantId: '7a1e59c6-a5ee-41f5-a950-cd6678471596',
          generatedAt: { seconds: 1_747_000_000, nanos: 0 },
          devices: [{ eui64: new Uint8Array(8).fill(1), serial: 'DNR-DK2515', hwModel: 64 }],
        },
      }).finish(),
    );
    expect(roster.devicesRoster!.devices![0]!.serial).toBe('DNR-DK2515');
    expect(roster.devicesRoster!.devices![0]!.hwModel).toBe(64);
    const joined = onrp.cloud.DownlinkEnvelope.decode(
      onrp.cloud.DownlinkEnvelope.encode({
        deviceJoined: {
          eui64: new Uint8Array(8),
          serial: 'DNR-DK2516',
          joinedAt: { seconds: 1, nanos: 0 },
        },
      }).finish(),
    );
    expect(joined.deviceJoined!.serial).toBe('DNR-DK2516');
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

// A publisher with a fake MQTT client that records what it is handed.
function publisher() {
  const sent: Array<{
    topic: string;
    env: onrp.cloud.DownlinkEnvelope;
    opts: { retain?: boolean; properties?: { contentType?: string } };
  }> = [];
  const svc = new MqttPublisherService();
  Object.assign(svc, {
    client: {
      publish: (topic: string, bytes: Buffer, opts: (typeof sent)[number]['opts']) =>
        sent.push({ topic, env: onrp.cloud.DownlinkEnvelope.decode(bytes), opts }),
    },
  });
  return { svc, sent };
}

describe('MqttPublisherService — roster', () => {
  it('retains the roster and carries each Long RD ID, 0 where none yet', async () => {
    const { svc, sent } = publisher();
    await svc.publishDevicesRoster('GW-01', {
      networkId: '7a1e59c6-a5ee-41f5-a950-cd6678471596',
      generatedAt: new Date(1_794_400_000_000),
      devices: [
        { eui64Hex: '02ce36fffee26999', serial: 'DNR-LAB001', longRdId: 0xefff },
        { eui64Hex: '02ce36fffee2699a', serial: 'DNR-LAB002' },
      ],
    });
    expect(sent.map((m) => m.topic)).toEqual(['tb/GW-01/devices/roster']);
    expect(sent[0]!.opts).toMatchObject({
      retain: true,
      properties: { contentType: 'application/x-protobuf' },
    });
    const roster = sent[0]!.env.devicesRoster!;
    expect(roster.tenantId).toBe('7a1e59c6-a5ee-41f5-a950-cd6678471596');
    // The protobuf's `_001` field name for the Long RD ID (until 2.4).
    expect(roster.devices!.map((d) => d.shortAddr ?? 0)).toEqual([0xefff, 0]);
    expect(Buffer.from(roster.devices![0]!.eui64!).toString('hex')).toBe('02ce36fffee26999');
  });
});

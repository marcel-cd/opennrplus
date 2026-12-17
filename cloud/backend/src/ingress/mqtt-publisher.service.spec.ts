// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it } from 'vitest';

describe('DownlinkEnvelope variants', () => {
  it('devices_roster round-trip, a node without a serial too', () => {
    const roster = onrp.cloud.DownlinkEnvelope.decode(
      onrp.cloud.DownlinkEnvelope.encode({
        devicesRoster: {
          networkUuid: '7a1e59c6-a5ee-41f5-a950-cd6678471596',
          generatedAt: { seconds: 1_747_000_000, nanos: 0 },
          devices: [
            { eui64: new Uint8Array(8).fill(1), serial: 'DNR-DK2515', hwModel: 64 },
            { eui64: new Uint8Array(8).fill(2), serial: '', hwModel: 64, longRdId: 0x0102 },
          ],
        },
      }).finish(),
    );
    expect(roster.devicesRoster!.devices![0]!.serial).toBe('DNR-DK2515');
    expect(roster.devicesRoster!.devices![0]!.hwModel).toBe(64);
    expect(roster.devicesRoster!.devices![1]!.serial).toBe('');
    expect(roster.devicesRoster!.devices![1]!.longRdId).toBe(0x0102);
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
        { eui64Hex: '02ce36fffee26999', serial: 'DNR-LAB001', longRdId: 0xefff, state: 'joined' },
        {
          eui64Hex: '02ce36fffee2699a',
          serial: 'DNR-LAB002',
          state: 'known',
          keyFpHex: '3263d2d66636fe5e9970b93c9440476d',
        },
      ],
    });
    expect(sent.map((m) => m.topic)).toEqual(['tb/GW-01/devices/roster']);
    expect(sent[0]!.opts).toMatchObject({
      retain: true,
      properties: { contentType: 'application/x-protobuf' },
    });
    const roster = sent[0]!.env.devicesRoster!;
    expect(roster.networkUuid).toBe('7a1e59c6-a5ee-41f5-a950-cd6678471596');
    expect(roster.devices!.map((d) => d.longRdId ?? 0)).toEqual([0xefff, 0]);
    expect(Buffer.from(roster.devices![0]!.eui64!).toString('hex')).toBe('02ce36fffee26999');
    // the state, and the key's fingerprint where the gateway needs it
    expect(roster.devices!.map((d) => d.state ?? 0)).toEqual([
      onrp.cloud.DeviceRosterEntry.State.STATE_JOINED,
      onrp.cloud.DeviceRosterEntry.State.STATE_KNOWN,
    ]);
    expect(roster.devices![0]!.keyFp?.length ?? 0).toBe(0);
    expect(Buffer.from(roster.devices![1]!.keyFp!).toString('hex')).toBe(
      '3263d2d66636fe5e9970b93c9440476d',
    );
  });
});

describe('MqttPublisherService — a node’s join record', () => {
  const EUI = '02ce36fffee26999';
  const joinRecord = new Uint8Array(96).fill(0x5a);
  const publicKey = new Uint8Array(64).fill(0xab);

  it('goes to the gateway on its join command topic, never retained', () => {
    const { svc, sent } = publisher();
    svc.publishNodeRecord('GW-02', {
      eui64Hex: EUI,
      joinRecord,
      publicKey,
      longRdId: 0x0102,
      hwModel: 64,
    });
    expect(sent.map((m) => m.topic)).toEqual(['tb/GW-02/join/cmd']);
    expect(sent[0]!.opts).toMatchObject({
      retain: false,
      properties: { contentType: 'application/x-protobuf' },
    });
    const record = sent[0]!.env.joinCommand!.record!;
    expect(Buffer.from(record.eui64!).toString('hex')).toBe(EUI);
    expect(Buffer.from(record.joinRecord!)).toEqual(Buffer.from(joinRecord));
    expect(Buffer.from(record.publicKey!)).toEqual(Buffer.from(publicKey));
    expect(record).toMatchObject({ longRdId: 0x0102, hwModel: 64 });
    expect(record.none ?? false).toBe(false);
    // Not a joining command: nothing opens or closes.
    expect(sent[0]!.env.joinCommand!.openS ?? 0).toBe(0);
  });

  it('says that the cloud has none, with the EUI-64 only', () => {
    const { svc, sent } = publisher();
    svc.publishNodeRecord('GW-02', { eui64Hex: EUI, none: true });
    const record = sent[0]!.env.joinCommand!.record!;
    expect(record.none).toBe(true);
    expect(Buffer.from(record.eui64!).toString('hex')).toBe(EUI);
    expect(record.joinRecord?.length ?? 0).toBe(0);
    expect(sent[0]!.opts.retain).toBe(false);
  });
});

describe('MqttPublisherService — a gateway that is gone', () => {
  it('clears what the cloud left retained for it', () => {
    const sent: Array<{ topic: string; octets: number; retain?: boolean }> = [];
    const svc = new MqttPublisherService();
    Object.assign(svc, {
      client: {
        publish: (topic: string, bytes: Buffer, opts: { retain?: boolean }) =>
          sent.push({ topic, octets: bytes.length, retain: opts.retain }),
      },
    });
    svc.clearRetained('GW-01');
    // Empty and retained: the broker forgets the topic.
    expect(sent).toEqual([
      { topic: 'tb/GW-01/network', octets: 0, retain: true },
      // Its own NetworkState: the network's keys.
      { topic: 'tb/GW-01/network/state', octets: 0, retain: true },
      { topic: 'tb/GW-01/devices/roster', octets: 0, retain: true },
      { topic: 'tb/GW-01/gw/settings', octets: 0, retain: true },
      // The node update's control.
      { topic: 'tb/GW-01/update/control', octets: 0, retain: true },
    ]);
  });
});

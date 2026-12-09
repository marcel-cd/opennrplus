// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { GatewaySettingsReport } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';

/** One encoded onrp.settings.Settings part. */
function part(p: onrp.settings.ISettings): Uint8Array {
  return onrp.settings.Settings.encode(p).finish();
}

describe('gw/settings (plan 4.10b, 4.5d-3a)', () => {
  it("merges the radio's parts and the host's, as the host concatenates them", () => {
    const radio1 = part({
      confName: 'dev',
      fixed: { mcs: 3, partLen: 4, door: 8, security: 1, rxMaxLen: 256, sduMax: 256 },
      macInitial: { radio: { txPowerDbm: 10 }, rach: { cwMinSig: 1 } },
    });
    const radio2 = part({
      macValue: { radio: { txPowerDbm: 12 }, rach: { cwMinSig: 1 } },
      macMin: { radio: { txPowerDbm: 0 }, rach: { cwMinSig: 0 } },
      // The default profile (id 0) and a value 0: proto3 sends neither field.
      macMax: {
        radio: { txPowerDbm: 23 },
        rach: { cwMinSig: 7 },
        airtime: [{ profile: 0, field: 3, value: 1 }],
      },
      // beacon (2).cluster_period_ms (1), by numbers
      macCoded: [{ group: 2, field: 1, values: [500, 1000, 2000] }],
    });
    const radio3 = part({ macCoded: [{ group: 8, field: 1, values: [1, 5, 10] }] });
    const host = part({
      hostConfName: 'dev',
      appInitial: { reportIntervalS: 60, diagIntervalS: 30 },
      appValue: { reportIntervalS: 120, diagIntervalS: 30 },
      appMin: { reportIntervalS: 10, diagIntervalS: 10 },
      appMax: { reportIntervalS: 86400, diagIntervalS: 3600 },
    });
    const settings = new Uint8Array([...radio1, ...radio2, ...radio3, ...host]);
    // The envelope as the host writes it: ts and code, then field 27 by
    // hand (tag (27 << 3) | 2 as a varint: 0xDA 0x01, the length).
    const head = onrp.cloud.UplinkEnvelope.encode({
      gatewayCode: 'GW-01',
      ts: { seconds: 1_796_000_000 },
    }).finish();
    const tag = [0xda, 0x01, ...encodeVarint(settings.length)];
    const payload = new Uint8Array([...head, ...tag, ...settings]);
    const topic = { root: 'tb', gatewayCode: 'GW-01', kind: 'gw', leaf: 'settings' } as const;
    const d = decodeProtobufUplink(topic, payload);
    expect(d.kind).toBe('gw/settings');
    if (d.kind !== 'gw/settings') return;
    expect(d.data.confName).toBe('dev');
    expect(d.data.hostConfName).toBe('dev');
    expect(d.data.fixed?.mcs).toBe(3);
    expect(d.data.mac?.initial).toEqual({ radio: { txPowerDbm: 10 }, rach: { cwMinSig: 1 } });
    expect(d.data.mac?.value.radio?.txPowerDbm).toBe(12);
    expect(d.data.mac?.max.rach?.cwMinSig).toBe(7);
    expect(d.data.mac?.max.airtime).toEqual([{ profile: 0, field: 3, value: 1 }]);
    expect(d.data.mac?.min.airtime).toBeUndefined();
    expect(GatewaySettingsReport.safeParse(d.data).success).toBe(true);
    expect(d.data.mac?.coded).toEqual({
      beacon: { clusterPeriodMs: [500, 1000, 2000] },
      keepalive: { ulPeriodS: [1, 5, 10] },
    });
    expect(d.data.app?.value.reportIntervalS).toBe(120);
    expect(d.data.app?.max.diagIntervalS).toBe(3600);
  });
});

function encodeVarint(n: number): number[] {
  const out: number[] = [];
  let v = n;
  while (v > 0x7f) {
    out.push((v & 0x7f) | 0x80);
    v >>>= 7;
  }
  out.push(v);
  return out;
}

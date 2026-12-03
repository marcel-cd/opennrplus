// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';

/** One encoded onrp.settings.Settings part. */
function part(p: onrp.settings.ISettings): Uint8Array {
  return onrp.settings.Settings.encode(p).finish();
}

describe('gw/settings (plan 4.10b)', () => {
  it("merges the radio's parts and the host's, as the host concatenates them", () => {
    const radio1 = part({
      confName: 'dev',
      fixed: { mcs: 3, partLen: 4, door: 8, security: 1, rxMaxLen: 256, sduMax: 256 },
      keys: [{ name: 'radio.tx_power_dbm', initial: 10, value: 12, min: 0, max: 23 }],
    });
    const radio2 = part({
      keys: [{ name: 'rach.cw_min_sig', initial: 1, value: 1, min: 0, max: 7 }],
    });
    const host = part({
      hostConfName: 'dev',
      app: [{ name: 'report_interval_s', initial: 60, value: 60, min: 10, max: 86400 }],
    });
    const settings = new Uint8Array([...radio1, ...radio2, ...host]);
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
    expect(d.data.keys.map((k) => k.name)).toEqual(['radio.tx_power_dbm', 'rach.cw_min_sig']);
    expect(d.data.keys[0]?.value).toBe(12);
    expect(d.data.app[0]?.name).toBe('report_interval_s');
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

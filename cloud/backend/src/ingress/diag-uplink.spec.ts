// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { DiagUplink, parseTopic } from '@opennrplus/shared';
import { decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { describe, expect, it } from 'vitest';
import { decodedToRaw } from './uplink-raw.js';

// Diagnostics (plan 6.2): a Report's sections, all fields as JSON.
describe('decodeProtobufUplink — diagnostics', () => {
  const ts = { seconds: 1796200000, nanos: 0 };

  it('decodes a node round of several sections in its mesh Envelope (dev/<eui>/status)', () => {
    const topic = parseTopic('tb/GW-01/dev/0011223344556677/status');
    if (!topic) throw new Error('topic');
    const mesh = onrp.mesh.Envelope.encode({
      onrpDiag: { seq: 3, sync: { rssi_2: -70, uptimeS: 90 }, macStats: { raTx: 28, raNoresp: 1 } },
    }).finish();
    const env = onrp.cloud.UplinkEnvelope.encode({
      ts,
      deviceFrame: { meshEnvelope: mesh },
    }).finish();
    const d = decodeProtobufUplink(topic, env);
    if (d.kind !== 'dev/diag') throw new Error(d.kind);
    expect(d.data.source).toBe('node');
    expect(d.data.seq).toBe(3);
    expect(d.data.full).toBe(false);
    expect(d.data.sections.map((s) => s.section)).toEqual(['sync', 'macStats']);
    const ms = d.data.sections[1]?.data ?? {};
    expect(ms.raTx).toBe(28);
    expect(ms.secErr).toBe(0); // zeros included
    expect(DiagUplink.safeParse(decodedToRaw(d)).success).toBe(true);
  });

  it('decodes the radio section as its bytes came, and the host one (gw/diag)', () => {
    const topic = parseTopic('tb/GW-01/gw/diag');
    if (!topic) throw new Error('topic');
    const child = {
      longId: 0x108,
      profile: 'listening',
      link: { alwaysListen: true },
      rssi_2: -70,
    };
    const radio = onrp.cloud.UplinkEnvelope.encode({
      ts,
      gatewayDiag: {
        source: onrp.cloud.GatewayDiag.Source.SOURCE_RADIO,
        report: { seq: 1, full: true, child },
      },
    }).finish();
    const r = decodeProtobufUplink(topic, radio);
    if (r.kind !== 'gw/diag') throw new Error(r.kind);
    expect(r.data.source).toBe('radio');
    expect(r.data.full).toBe(true);
    expect(r.data.sections).toHaveLength(1);
    const c = r.data.sections[0]?.data ?? {};
    expect(r.data.sections[0]?.section).toBe('child');
    expect(c.profile).toBe('listening');
    expect((c.link as { alwaysListen: boolean }).alwaysListen).toBe(true);

    const host = onrp.cloud.UplinkEnvelope.encode({
      ts,
      gatewayDiag: {
        source: onrp.cloud.GatewayDiag.Source.SOURCE_HOST,
        report: { seq: 1, host: { heapFree: 84000, linkVersion: 6 } },
      },
    }).finish();
    const h = decodeProtobufUplink(topic, host);
    if (h.kind !== 'gw/diag') throw new Error(h.kind);
    expect(h.data.source).toBe('host');
    expect(h.data.sections[0]?.data.linkVersion).toBe(6);
  });

  it('refuses a report without a source, or without a section', () => {
    const topic = parseTopic('tb/GW-01/gw/diag');
    if (!topic) throw new Error('topic');
    const bad = onrp.cloud.UplinkEnvelope.encode({
      ts,
      gatewayDiag: { report: { seq: 1 } },
    }).finish();
    expect(() => decodeProtobufUplink(topic, bad)).toThrow(/source/);
    const empty = onrp.cloud.UplinkEnvelope.encode({
      ts,
      gatewayDiag: { source: onrp.cloud.GatewayDiag.Source.SOURCE_HOST, report: { seq: 1 } },
    }).finish();
    expect(() => decodeProtobufUplink(topic, empty)).toThrow(/section/);
  });
});

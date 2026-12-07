// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// Diagnostics (plan 01 6.2, proto/diagnostics_001.proto): a Report of a
// device's round — a node's in its mesh Envelope (tb/<gw>/dev/<eui64>/status),
// the radio's or the host's in GatewayDiag (tb/<gw>/gw/diag) — its sections
// as JSON with every field, zeros included. A field more in the proto needs
// no change here.

import { onrp } from '../proto/generated/uplinks.js';

export type DiagSource = 'node' | 'radio' | 'host';

/** The sections a Report may carry (camelCase as protobufjs names them). */
export const DIAG_SECTIONS = [
  'sync',
  'mac',
  'system',
  'macStats',
  'data',
  'net',
  'fmap',
  'child',
  'host',
  'cell',
] as const;

export interface DecodedDiag {
  ts: Date;
  source: DiagSource;
  /** The round since the command: 1, 2, … */
  seq: number;
  /** A full round; else only what changed, counters as their rise. */
  full: boolean;
  sections: { section: string; data: Record<string, unknown> }[];
}

const AS_JSON = { longs: Number, enums: Number, defaults: true } as const;

export function decodeDiagReport(r: onrp.diag.IReport, ts: Date, source: DiagSource): DecodedDiag {
  const msg = r instanceof onrp.diag.Report ? r : onrp.diag.Report.fromObject(r);
  const o = onrp.diag.Report.toObject(msg, AS_JSON) as Record<string, unknown>;
  const sections = DIAG_SECTIONS.filter((k) => o[k] != null).map((k) => ({
    section: k,
    data: o[k] as Record<string, unknown>,
  }));
  if (sections.length === 0) throw new Error('diagnostics report without a section');
  return { ts, source, seq: Number(o.seq ?? 0), full: o.full === true, sections };
}

export function decodeGatewayDiag(g: onrp.cloud.IGatewayDiag, ts: Date): DecodedDiag {
  const S = onrp.cloud.GatewayDiag.Source;
  const source = g.source === S.SOURCE_RADIO ? 'radio' : g.source === S.SOURCE_HOST ? 'host' : null;
  if (!source) throw new Error(`gateway_diag.source ${g.source} unknown`);
  if (!g.report) throw new Error('gateway_diag without a report');
  return decodeDiagReport(g.report, ts, source);
}

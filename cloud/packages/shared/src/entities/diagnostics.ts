// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

/**
 * Diagnostics, live only (plan 01 6.3b; decided by the user 2026-12-03:
 * "Diagnostics On / Off", "only do realtime"). While on, every gateway
 * (radio, host) and every node reports a round every interval; the cloud
 * keeps each one's latest round in memory and pushes it (`diag:update`).
 * Nothing is stored.
 */
export const DiagnosticsChange = z
  .object({
    on: z.boolean().optional(),
    // A round every (s); null: the settings file's (DIAG_INTERVAL_KEY).
    intervalS: z.number().int().min(10).max(3_600).nullable().optional(),
  })
  .strict();
export type DiagnosticsChange = z.infer<typeof DiagnosticsChange>;

/** The app key the gateways report with the file's interval (Kconfig.apps). */
export const DIAG_INTERVAL_KEY = 'diag.interval_s';
/** Without a gateway's report and without the operator's value. */
export const DIAG_INTERVAL_DEFAULT_S = 30;

/** One reporter's latest round: a gateway's radio or host, or a node. */
export const DiagLive = z.object({
  source: z.enum(['node', 'radio', 'host']),
  gatewayId: z.string(),
  deviceId: z.string().nullable(),
  // When its last round came, the round's number, the rounds since on.
  at: z.coerce.date(),
  seq: z.number().int(),
  rounds: z.number().int(),
  // A node's round went missing since its last full one: counters short.
  approx: z.boolean(),
  // Section → its latest values; a node's counters as totals.
  sections: z.record(z.string(), z.record(z.string(), z.unknown())),
  // The radio's children (`child`), one each, from its latest rounds.
  children: z.array(z.record(z.string(), z.unknown())),
});
export type DiagLive = z.infer<typeof DiagLive>;

export const DiagnosticsState = z.object({
  on: z.boolean(),
  // The interval in use, and the operator's value (null: the file's).
  intervalS: z.number().int(),
  intervalSet: z.number().int().nullable(),
  live: z.array(DiagLive),
});
export type DiagnosticsState = z.infer<typeof DiagnosticsState>;

/** The key of a reporter in `live` and in the `diag:update` push. */
export function diagLiveKey(d: Pick<DiagLive, 'source' | 'gatewayId' | 'deviceId'>): string {
  return d.source === 'node' ? `node:${d.deviceId}` : `${d.source}:${d.gatewayId}`;
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { Eui64Hex } from './ids.js';

/** A decision of a gateway's join server (doc/architecture.org J3). */
export const JoinLogEvent = z.enum([
  'admitted',
  'rejoined',
  'pending',
  'refused',
  'edhoc_failed',
  'removed',
  'window_open',
  'window_closed',
]);
export type JoinLogEvent = z.infer<typeof JoinLogEvent>;

/** How a gateway admitted a node (J2). */
export const JoinHow = z.enum(['local', 'remote', 'known']);
export type JoinHow = z.infer<typeof JoinHow>;

/** One entry of a gateway's join log, as `GET /api/join-log` lists it. */
export const JoinLogItem = z.object({
  gatewayCode: z.string().nullable(),
  seq: z.number().int().nonnegative(),
  // The gateway's time as it reported it: unix seconds, or its uptime
  // below 10^9; `at` is the same as a date when it is unix time.
  t: z.number().int().nonnegative(),
  at: z.coerce.date().nullable(),
  event: JoinLogEvent,
  eui64: Eui64Hex.nullable(),
  // admitted: how (1 local, 2 remote, 3 known); refused: the reason's
  // code; window open: its seconds, -1 until closed; EDHOC failed: the
  // error; removed: 0 at the gateway, 1 released, 2 blocked in the cloud.
  detail: z.number().int(),
  reason: z.string().nullable(),
  // The window's events: Local or Remote (plan 3.4d2).
  how: JoinHow.nullable(),
  receivedAt: z.coerce.date(),
});
export type JoinLogItem = z.infer<typeof JoinLogItem>;

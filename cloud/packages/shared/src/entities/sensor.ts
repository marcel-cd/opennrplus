// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

/**
 * One sensor report of a node (OnrpSensorReport, plan 01 5.3 / 5.4), as
 * `GET /api/devices/<id>/readings` lists it. A null value: not read.
 */
export const SensorReading = z.object({
  ts: z.coerce.date(),
  temperatureC: z.number().nullable(),
  humidityPct: z.number().nullable(),
  pressureHpa: z.number().nullable(),
  gasOhm: z.number().int().nullable(),
  batteryMv: z.number().int().nullable(),
  charging: z.boolean().nullable(),
  /** The node's events' outbox (plan 4.5f): waiting for the backend; dropped by a full ring. */
  outboxPending: z.number().int().nullable(),
  outboxLost: z.number().int().nullable(),
});
export type SensorReading = z.infer<typeof SensorReading>;

/** A node's latest reading and how many came in 24 h (plan 6.3c). */
export const LatestReading = z.object({
  deviceId: z.string(),
  reading: SensorReading.nullable(),
  count24h: z.number().int(),
});
export type LatestReading = z.infer<typeof LatestReading>;

/** A button press or motion at a node (OnrpNodeEvent). */
export const NodeEventKind = z.enum(['button', 'motion']);
export type NodeEventKind = z.infer<typeof NodeEventKind>;

export const NodeEventItem = z.object({
  ts: z.coerce.date(),
  kind: NodeEventKind,
});
export type NodeEventItem = z.infer<typeof NodeEventItem>;

/** The node's RGB LED from the UI (OnrpLedSet); 0, 0, 0 is off. */
export const LedSetInput = z.object({
  red: z.number().int().min(0).max(255),
  green: z.number().int().min(0).max(255),
  blue: z.number().int().min(0).max(255),
});
export type LedSetInput = z.infer<typeof LedSetInput>;

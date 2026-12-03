// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

/**
 * Diagnostics on command (plan 01 6.2): the operator turns them on for the
 * whole network for a time; every gateway (radio, host) and every node sends
 * a round of sections every interval until then. `seconds` 0 turns them off.
 */
export const DiagnosticsStart = z
  .object({
    seconds: z.number().int().min(0).max(86_400),
    intervalS: z.number().int().min(10).max(3_600),
  })
  .strict();
export type DiagnosticsStart = z.infer<typeof DiagnosticsStart>;

/** The window and what came in since it started. */
export const DiagnosticsState = z.object({
  active: z.boolean(),
  until: z.coerce.date().nullable(),
  intervalS: z.number().int().nullable(),
  startedAt: z.coerce.date().nullable(),
  // Sections received since startedAt, by source; devices among them.
  sections: z.object({ node: z.number(), radio: z.number(), host: z.number() }),
  devices: z.number().int(),
  // Kept this long (days).
  keepDays: z.number().int(),
});
export type DiagnosticsState = z.infer<typeof DiagnosticsState>;

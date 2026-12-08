// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Liveness } from '../../lib/liveness.js';
import { Status, type Tone } from '../ui/Page.js';

export const LIVENESS: Record<Liveness, { label: string; tone: Tone }> = {
  reporting: { label: 'Reporting', tone: 'ok' },
  // Neutral: its first report is still to come.
  waiting: { label: 'Joined · no report yet', tone: 'off' },
  silent: { label: 'Silent', tone: 'err' },
};

/** A node's liveness as a status dot and word (lib/liveness.ts). */
export function NodeStatus({ liveness }: { liveness: Liveness }) {
  const l = LIVENESS[liveness];
  return <Status tone={l.tone}>{l.label}</Status>;
}

/** The same as a pill, under a page's title. */
export function NodeStatusPill({ liveness }: { liveness: Liveness }) {
  const l = LIVENESS[liveness];
  return <span className={`pill ${l.tone}`}>{l.label}</span>;
}

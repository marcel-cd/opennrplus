// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { NodeEventItem } from '@opennrplus/shared';
import { fmtDateTime } from '../../lib/format.js';
import { EVENT_KIND, EVENT_TIME_NOT_KNOWN } from '../../lib/node-messages.js';

/** How many of the newest events the list shows. */
const SHOWN = 8;

/**
 * A node's newest events, newest first, each with its time. An event the
 * node could send only after a restart has no time of its own: it stands
 * with the time it arrived, and says so.
 */
export function NodeEvents({ events }: { events: NodeEventItem[] }) {
  if (events.length === 0) return null;
  return (
    <ol className="events" aria-label="Newest events">
      {events.slice(0, SHOWN).map((e) => (
        <li key={e.id}>
          <time>{fmtDateTime(e.ts)}</time>
          <span>
            {EVENT_KIND[e.kind]}
            {!e.timeKnown && <span className="hint"> · {EVENT_TIME_NOT_KNOWN}</span>}
          </span>
        </li>
      ))}
    </ol>
  );
}

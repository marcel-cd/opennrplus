// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { JoinLogItem } from '@opennrplus/shared';
import { useState } from 'react';
import { useJoinLog } from '../../hooks/api/join-log.js';
import { fmtDateTime } from '../../lib/format.js';
import { Card } from '../ui/Page.js';

const HOW = ['', 'at the gateway', 'after approval here', 'as registered beforehand'];
const REMOVED = ['at the gateway', 'released here', 'blocked here'];

/** A join server's decision in words (doc/architecture.org J3). */
export function joinText(e: JoinLogItem, names: Map<string, string>): string {
  const who = e.eui64 ? (names.get(e.eui64) ?? e.eui64) : 'a node';
  const gw = e.gatewayCode ? ` (${e.gatewayCode})` : '';
  switch (e.event) {
    case 'admitted':
      return `${who} admitted ${HOW[e.detail] ?? ''}${gw}`;
    case 'rejoined':
      return `${who} joined again${gw}`;
    case 'pending':
      return `${who} asked to join and waits for approval${gw}`;
    case 'refused':
      return `${who} refused: ${e.reason ?? `code ${e.detail}`}${gw}`;
    case 'edhoc_failed':
      return `${who}: its proof of identity (EDHOC) failed, error ${e.detail}${gw}`;
    case 'removed':
      return `${who} removed ${REMOVED[e.detail] ?? ''}${gw}`;
    case 'window_open':
      return `Joining opened ${e.how === 'local' ? 'at the gateway (button)' : 'here'}${
        e.detail > 0 ? ` for ${Math.round(e.detail / 60)} min` : ' until closed'
      }${gw}`;
    case 'window_closed':
      return `Joining closed${gw}`;
  }
}

export function JoinLogCard({ names }: { names: Map<string, string> }) {
  const log = useJoinLog().data ?? [];
  const [all, setAll] = useState(false);
  const shown = all ? log : log.slice(0, 8);
  return (
    <Card
      title="Join log"
      hint="What the gateways' join servers decided, newest first."
      aside={
        log.length > 8 && (
          <button type="button" className="btn small" onClick={() => setAll(!all)}>
            {all ? 'Fewer' : `All ${log.length} entries`}
          </button>
        )
      }
    >
      <ol className="events">
        {shown.map((e) => (
          <li key={`${e.gatewayCode}-${e.seq}`}>
            <time>{fmtDateTime(e.at ?? e.receivedAt)}</time>
            <span style={e.event === 'refused' ? { color: 'var(--err)' } : undefined}>
              {joinText(e, names)}
            </span>
          </li>
        ))}
      </ol>
      {log.length === 0 && <span className="hint">Nothing yet.</span>}
    </Card>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useState } from 'react';
import { useDevices } from '../../hooks/api/devices.js';
import { useGateways } from '../../hooks/api/gateways.js';
import { useJoinLog } from '../../hooks/api/join-log.js';
import { usePendingClaims } from '../../hooks/api/pending-claims.js';
import { useRegisteredNodes } from '../../hooks/api/registered-nodes.js';
import { useJoining } from '../../hooks/useJoining.js';
import { askingNodes, recentJoins, recentRejoins } from '../../lib/join-nodes.js';
import { refusals } from '../../lib/join-refusals.js';
import { nodeViews } from '../../lib/nodes.js';
import { Card } from '../ui/Page.js';
import { AskingNodes } from './AskingNodes.js';
import { JoinControls } from './JoinControls.js';
import { JoinedNodes } from './JoinedNodes.js';
import { JoinStates } from './JoinStates.js';
import { TurnedAway } from './TurnedAway.js';

/** Joins, admissions and refusals this long ago still show. */
const RECENT_MS = 3_600_000;

/**
 * Joining opened by the operator and what comes of it (doc/architecture.org
 * J2 Remote): the state at each gateway, the nodes that ask, those that
 * joined and those turned away. For one gateway (its page), or for every
 * gateway or one chosen here (Add nodes).
 */
export function JoinPanel({ gatewayId }: { gatewayId?: string }) {
  const [where, setWhere] = useState('');
  const join = useJoining(gatewayId ?? (where || null));
  const gateways = (useGateways().data ?? []).filter((g) => g.enrolledAt);
  const asking = askingNodes(usePendingClaims(join.open).data ?? [], join.codes);
  const approved = asking.some((p) => p.adminApproved);
  const nodes = nodeViews(useDevices().data, useRegisteredNodes(join.open || approved).data);
  const log = useJoinLog(join.open).data ?? [];
  const since = Date.now() - RECENT_MS;
  const joined = recentJoins(nodes, since, join.codes);
  const rejoined = recentRejoins(log, nodes, since, join.codes).filter(
    (r) => !joined.includes(r.node),
  );
  const refused = refusals(log, since, join.codes);
  const names = new Map(nodes.flatMap((n) => (n.eui64 ? [[n.eui64, n.name] as const] : [])));

  const whereSelect = gatewayId ? undefined : (
    <label className="lbl">
      <span>Where</span>
      <select className="field" value={where} onChange={(e) => setWhere(e.target.value)}>
        <option value="">All gateways</option>
        {gateways.map((g) => (
          <option key={g.id} value={g.id}>
            {g.name ?? g.code}
          </option>
        ))}
      </select>
    </label>
  );

  return (
    <Card id="joining" title="Joining" hint="Open it, then decide for each node that asks.">
      <JoinStates at={join.at} />
      <JoinControls join={join} where={whereSelect} />
      <AskingNodes asking={asking} gateways={gateways} />
      <JoinedNodes joined={joined} rejoined={rejoined} gateways={gateways} />
      {join.open && asking.length === 0 && (
        <div className="note stack" style={{ gap: 4 }}>
          <b>
            {joined.length || rejoined.length ? 'No other node asks.' : 'No node has asked yet.'}
          </b>
          <span>
            A node without a network looks for an open gateway by itself: it asks within about half
            a minute. One that saves power looks only every few minutes, up to 10: press its button
            to make it look now. Compare the key fingerprint it shows with the one here before you
            approve.
          </span>
        </div>
      )}
      <TurnedAway refused={refused} gateways={gateways} names={names} />
    </Card>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { JoiningAt } from '../../hooks/useJoining.js';
import { ago } from '../../lib/format.js';
import { type JoinState, joiningHeadline } from '../../lib/joining.js';
import { gatewayName, gatewayOnline } from '../../lib/nodes.js';
import { Hint, Status, type Tone } from '../ui/Page.js';

function tone(s: JoinState): Tone {
  if (s.kind === 'open') return 'ok';
  if (s.kind === 'closed') return 'off';
  return s.late ? 'err' : 'live';
}

/** What a gateway that did not answer is doing, as far as the cloud knows. */
function lateHint(a: JoiningAt): string {
  const last = ago(a.gateway.lastSeenAt);
  return gatewayOnline(a.gateway)
    ? `It is online, its last status came ${last}: the command may not have reached it. Try again.`
    : `It is offline: its last status came ${last}. Check its power and network cable.`;
}

/** Joining at each gateway, in one plain line each (doc/architecture.org J2). */
export function JoinStates({ at }: { at: JoiningAt[] }) {
  if (at.length === 0) return <Hint>No gateway yet: add one first.</Hint>;
  return (
    <ul className="join-states">
      {at.map((a) => (
        <li key={a.gateway.id}>
          <Status tone={tone(a.state)}>
            <span className="join-state">{joiningHeadline(a.state, gatewayName(a.gateway))}</span>
          </Status>
          {(a.state.kind === 'opening' || a.state.kind === 'closing') && a.state.late && (
            <Hint>{lateHint(a)}</Hint>
          )}
        </li>
      ))}
    </ul>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway, PairingCode } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { clock } from '../../lib/format.js';
import { gatewayLabel } from '../../lib/gateway-adding.js';
import { Hint, Status } from '../ui/Page.js';

/** A pairing code as the operator reads it off: the code, the address, the time left. */
export function PairingCodeView({
  pairing,
  secondsLeft,
  outcome,
  added,
}: {
  pairing: PairingCode;
  secondsLeft: number;
  /** What the code does when a gateway uses it. */
  outcome: string;
  /** The gateway that used it, once one has. */
  added: Gateway | null;
}) {
  const expired = secondsLeft === 0;
  if (added) {
    return (
      <div className="pairing">
        <Status tone="ok">{gatewayLabel(added)} was added with the pairing code.</Status>
        <p>It has its certificate and connects by itself.</p>
        <div>
          <Link to="/gateways/$gatewayId" params={{ gatewayId: added.id }} className="btn primary">
            Open {gatewayLabel(added)}
          </Link>
        </div>
      </div>
    );
  }
  return (
    <div className={`pairing${expired ? ' expired' : ''}`}>
      <div className="values">
        <div className="lbl">
          <span>Pairing code</span>
          <span className="code">{pairing.code}</span>
        </div>
        <div className="lbl">
          <span>Cloud address</span>
          <span className="address">{pairing.cloudAddress}</span>
        </div>
      </div>
      {expired ? (
        <Status tone="off">Expired. Get a new code.</Status>
      ) : (
        <Status tone="ok">Valid for {clock(secondsLeft)}</Status>
      )}
      <p>
        Hold the gateway's button for 3 seconds, open its setup page in a browser and enter this
        address and code. Then press the button as many times as the page says.
      </p>
      <Hint>{outcome} The code works once and is not shown again.</Hint>
    </div>
  );
}

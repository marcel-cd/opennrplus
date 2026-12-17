// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useState } from 'react';
import { usePairingCode } from '../../hooks/api/gateway-adding.js';
import { useGateways } from '../../hooks/api/gateways.js';
import { useSecondsLeft } from '../../hooks/useSecondsLeft.js';
import { ApiError } from '../../lib/api.js';
import {
  addedSince,
  addInput,
  certDates,
  NO_CHOICE,
  pairingOutcome,
} from '../../lib/gateway-adding.js';
import { Card } from '../ui/Page.js';
import { AddGatewayFields } from './AddGatewayFields.js';
import { PairingCodeView } from './PairingCodeView.js';

/**
 * For a gateway that cannot find this cloud by itself (rule G1): a
 * one-time code that the operator types into the gateway's setup page,
 * with the cloud's address. The code lives in this component only.
 */
export function PairingCodeCard() {
  const [choice, setChoice] = useState(NO_CHOICE);
  const [options, setOptions] = useState(false);
  // The gateways as they were when the code was made: the one that used it
  // is the one that got a certificate since.
  const [before, setBefore] = useState<Map<string, string> | null>(null);
  const gateways = useGateways().data ?? [];
  const pairing = usePairingCode();
  const code = pairing.data;
  const added = code && before ? addedSince(before, gateways) : null;
  const secondsLeft = useSecondsLeft(code?.expiresAt);
  const valid = !!code && secondsLeft > 0;
  const err =
    pairing.error instanceof ApiError
      ? pairing.error.message
      : pairing.error
        ? 'No pairing code.'
        : null;

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setBefore(certDates(gateways));
    pairing.mutate(addInput(choice));
  };

  return (
    <Card
      title="The gateway is in another network"
      hint="It cannot find this cloud by itself: it needs the cloud's address and a pairing code."
    >
      {code && pairing.variables && (
        <PairingCodeView
          pairing={code}
          secondsLeft={secondsLeft}
          outcome={pairingOutcome(pairing.variables, gateways)}
          added={added}
        />
      )}
      <form className="stack" onSubmit={submit}>
        {options && <AddGatewayFields value={choice} onChange={setChoice} gateways={gateways} />}
        <div className="form-row" style={{ alignItems: 'center' }}>
          <button
            type="submit"
            className={`btn${valid && !added ? '' : ' primary'}`}
            disabled={pairing.isPending}
          >
            {code ? 'Get a new pairing code' : 'Get a pairing code'}
          </button>
          <button
            type="button"
            className="btn"
            aria-expanded={options}
            onClick={() => setOptions(!options)}
          >
            {options ? 'Hide the options' : 'Name, code or replacement'}
          </button>
          {err && <span className="error-text">{err}</span>}
        </div>
      </form>
    </Card>
  );
}

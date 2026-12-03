// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useNavigate } from '@tanstack/react-router';
import { useState } from 'react';
import { Card, Page } from '../../components/ui/Page.js';
import { useClaimGateway } from '../../hooks/api/gateways.js';
import { ApiError } from '../../lib/api.js';

/** Claim a gateway by its serial and claim token (plan 6.3d; pairing: 2.7). */
export function AddGatewayPage() {
  const claim = useClaimGateway();
  const nav = useNavigate();
  const [serial, setSerial] = useState('');
  const [token, setToken] = useState('');
  const [name, setName] = useState('');
  const err =
    claim.error instanceof ApiError ? claim.error.message : claim.error ? 'Not claimed.' : null;
  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    claim.mutate(
      {
        serial: serial.trim(),
        claimToken: token.trim(),
        ...(name.trim() ? { name: name.trim() } : {}),
      },
      { onSuccess: (g) => void nav({ to: '/gateways/$gatewayId', params: { gatewayId: g.id } }) },
    );
  };
  return (
    <Page
      title="Add a gateway"
      back={{ to: '/gateways', label: 'Gateways' }}
      sub="A gateway connects the radio network to this cloud. It makes its own key; nothing secret is printed on it."
    >
      <Card
        title="Claim it with its serial and claim token"
        hint="Both come from the factory tool that registered it (tools/factory-cli)."
      >
        <form className="form-row" onSubmit={submit}>
          <label className="lbl">
            <span>Serial</span>
            <input
              className="field mono"
              required
              value={serial}
              onChange={(e) => setSerial(e.target.value)}
              placeholder="GW-…"
            />
          </label>
          <label className="lbl">
            <span>Claim token</span>
            <input
              className="field mono"
              required
              minLength={8}
              value={token}
              onChange={(e) => setToken(e.target.value)}
            />
          </label>
          <label className="lbl">
            <span>Name</span>
            <input
              className="field"
              value={name}
              onChange={(e) => setName(e.target.value)}
              placeholder="Optional"
            />
          </label>
          <button type="submit" className="btn primary" disabled={claim.isPending}>
            Claim
          </button>
          {err && <span className="error-text">{err}</span>}
        </form>
      </Card>
      <Card muted title="Then">
        <ol
          style={{ margin: 0, paddingLeft: 20, display: 'flex', flexDirection: 'column', gap: 6 }}
        >
          <li>
            Power the gateway with its Ethernet cable. It enrols at this cloud by itself and gets
            its certificate.
          </li>
          <li>
            It reports the settings file it was built with; its radio must have been built with the
            network's file, or the cloud shows the difference under Problems.
          </li>
          <li>It takes the network's Network ID and keys and starts sending beacons.</li>
        </ol>
        <span className="hint">
          Easier ways in — a pairing code, finding it in the same network, a QR code from its maker
          — are planned (plan 2.7).
        </span>
      </Card>
    </Page>
  );
}

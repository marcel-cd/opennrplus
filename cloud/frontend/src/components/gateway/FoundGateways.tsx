// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useFoundGateways } from '../../hooks/api/gateway-adding.js';
import { Card, Empty, Hint } from '../ui/Page.js';
import { FoundGatewayRow } from './FoundGatewayRow.js';

const POLL_MS = 3000;

/**
 * The gateways in the cloud's own network that wait to be added (rule
 * G1): each found it by itself and keeps saying hello.
 */
export function FoundGateways() {
  const found = useFoundGateways(POLL_MS);
  const rows = found.data ?? [];
  const title = found.isLoading
    ? 'Looking…'
    : found.isError
      ? 'The list of found gateways did not load'
      : 'No new gateway found yet';
  return (
    <Card
      title="Found in your network"
      hint="Compare the fingerprint with the one the gateway shows (its setup page or its log) before you add it."
    >
      {rows.length === 0 ? (
        <Empty title={title}>
          {!found.isError && (
            <p className="hint">
              Plug a gateway into the same network as this cloud; it appears here by itself within a
              few seconds.
            </p>
          )}
        </Empty>
      ) : (
        <>
          {rows.map((g) => (
            <FoundGatewayRow key={g.id} gateway={g} />
          ))}
          <Hint>An ignored gateway stays hidden for a day.</Hint>
        </>
      )}
    </Card>
  );
}

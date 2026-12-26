// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { FoundGateways } from '../../components/gateway/FoundGateways.js';
import { PairingCodeCard } from '../../components/gateway/PairingCodeCard.js';
import { Card, Page } from '../../components/ui/Page.js';

/**
 * Adding a gateway (rule G1): one that found this cloud in its
 * own network, or one in another network with a pairing code.
 */
export function AddGatewayPage() {
  return (
    <Page
      title="Add a gateway"
      back={{ to: '/gateways', label: 'Gateways' }}
      sub="A gateway connects the radio network to this cloud. It makes its own key; nothing secret is printed on it."
    >
      <FoundGateways />
      <PairingCodeCard />
      <Card muted title="Then">
        <ol
          style={{ margin: 0, paddingLeft: 20, display: 'flex', flexDirection: 'column', gap: 6 }}
        >
          <li>
            The gateway gets its certificate from this cloud and connects by itself. One that runs a
            network with nodes already waits until somebody accepts this cloud at the gateway.
          </li>
          <li>
            It reports the settings file it was built with; its radio must have been built with the
            network's file, or the cloud shows the difference under Problems.
          </li>
          <li>It takes the network's Network ID and keys and starts sending beacons.</li>
        </ol>
      </Card>
    </Page>
  );
}

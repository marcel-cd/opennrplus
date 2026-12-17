// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { buildNetworkModel, type NetworkModel } from '../lib/network-model.js';
import { nodeViews } from '../lib/nodes.js';
import { useDevices } from './api/devices.js';
import { useDiagnostics } from './api/diagnostics.js';
import { useGateways } from './api/gateways.js';
import { useRegisteredNodes } from './api/registered-nodes.js';

export type { GatewayModel, NodeModel } from '../lib/network-model.js';

/** The network as the pages show it: gateways, their nodes, the live rounds. */
export function useNetworkModel(): NetworkModel {
  const diag = useDiagnostics().data;
  const gws = (useGateways().data ?? []).filter((g) => g.enrolledAt);
  const views = nodeViews(useDevices().data, useRegisteredNodes().data);
  return buildNetworkModel(diag, gws, views);
}

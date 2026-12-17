// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type Liveness, nodeLiveness } from '../lib/liveness.js';
import { gatewayOnline, type NodeView, reportIntervalS, servingGateway } from '../lib/nodes.js';
import { useGateways } from './api/gateways.js';
import { useNetwork, useNetworkSettings } from './api/network.js';
import { useNetworkModel } from './useNetworkModel.js';

/**
 * A node's liveness as every page shows it: by its reports, and never
 * online while the gateway its data comes through is offline or while it
 * is known to have no parent (lib/no-parent.ts).
 */
export function useNodeLiveness(): (n: Pick<NodeView, 'device' | 'reg'>) => Liveness {
  const gateways = useGateways().data ?? [];
  const iv = reportIntervalS(useNetwork().data, useNetworkSettings().data);
  const lost = new Set(
    useNetworkModel()
      .nodes.filter((n) => n.noParent)
      .map((n) => n.device.id),
  );
  return (n) => {
    const g = servingGateway(n, gateways);
    const l = nodeLiveness(n, iv, Date.now(), !g || gatewayOnline(g));
    return l === 'online' && lost.has(n.device.id) ? 'offline' : l;
  };
}

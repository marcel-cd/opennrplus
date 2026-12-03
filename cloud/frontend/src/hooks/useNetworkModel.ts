// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, Gateway } from '@opennrplus/shared';
import { childOf, hostLive, nodeLive, num, radioLive, type Section, sec } from '../lib/diag.js';
import { type NodeView, nodeViews } from '../lib/nodes.js';
import { useDevices } from './api/devices.js';
import { useDiagnostics } from './api/diagnostics.js';
import { useGateways } from './api/gateways.js';
import { useRegisteredNodes } from './api/registered-nodes.js';

export interface NodeModel extends NodeView {
  gateway: Gateway | undefined;
  live: DiagLive | undefined;
  /** The gateway radio's view of it (`child`). */
  child: Section | undefined;
  /** Hops to the sink: its parent's route cost + 1 (live). */
  hops: number | null;
}

export interface GatewayModel {
  gateway: Gateway;
  radio: DiagLive | undefined;
  host: DiagLive | undefined;
  nodes: NodeModel[];
}

/** The network as the Network tabs show it: gateways, their nodes, the live rounds. */
export function useNetworkModel() {
  const diag = useDiagnostics().data;
  const gws = (useGateways().data ?? []).filter((g) => g.enrolledAt);
  const views = nodeViews(useDevices().data, useRegisteredNodes().data);
  const nodes: NodeModel[] = views.map((v) => {
    const gateway = gws.find((g) => g.code === v.reg?.admittedBy);
    const live = nodeLive(diag, v.device.id);
    const cost = num(sec(live, 'sync'), 'routeCost') ?? num(sec(live, 'mac'), 'routeCost');
    return {
      ...v,
      gateway,
      live,
      child: gateway ? childOf(radioLive(diag, gateway.id), v.reg?.longRdId) : undefined,
      hops: live && cost != null ? cost + 1 : null,
    };
  });
  const gateways: GatewayModel[] = gws.map((g) => ({
    gateway: g,
    radio: radioLive(diag, g.id),
    host: hostLive(diag, g.id),
    nodes: nodes.filter((n) => n.gateway?.id === g.id),
  }));
  return { on: !!diag?.on, diag, nodes, gateways };
}

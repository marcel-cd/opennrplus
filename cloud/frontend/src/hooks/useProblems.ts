// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { plural } from '../lib/format.js';
import { acceptReason, acceptSteps, waitsToBeAccepted } from '../lib/gateway-accept.js';
import { nodeLiveness, restarting } from '../lib/liveness.js';
import {
  gatewayName,
  gatewayOnline,
  nodeViews,
  reportIntervalS,
  servingGateway,
} from '../lib/nodes.js';
import { useLatestReadings } from './api/device-data.js';
import { useDevices } from './api/devices.js';
import { useGateways } from './api/gateways.js';
import { useNetwork, useNetworkSettings } from './api/network.js';
import { usePendingClaims } from './api/pending-claims.js';
import { useRegisteredNodes } from './api/registered-nodes.js';

/** Below this a Thingy's LiPo is nearly empty (impl. choice). */
const BATTERY_LOW_MV = 3500;
// A node restarting with new firmware goes back to its old one after 600 s.
const RESTART_MS = 10 * 60_000;

export interface Problem {
  id: string;
  tone: 'err' | 'warn';
  title: string;
  detail: string;
  check: string;
  to: string;
  params?: Record<string, string>;
}

/**
 * What needs a look, worked out from what the UI already
 * loads: nothing stored, nothing new on the wire.
 */
export function useProblems(): Problem[] {
  const gateways = useGateways().data ?? [];
  const devices = useDevices().data;
  const reg = useRegisteredNodes().data;
  const pending = usePendingClaims().data ?? [];
  const latest = useLatestReadings().data ?? [];
  const net = useNetwork().data;
  const settings = useNetworkSettings().data;
  const iv = reportIntervalS(net, settings);
  const out: Problem[] = [];

  for (const g of gateways.filter((x) => x.enrolledAt && !gatewayOnline(x))) {
    if (waitsToBeAccepted(g)) {
      out.push({
        id: `gw-${g.id}`,
        tone: 'warn',
        title: `${gatewayName(g)} waits to be accepted at the gateway`,
        detail: acceptReason(g.waitsWithNodes ?? 0),
        check: acceptSteps(g).join(' '),
        to: '/gateways/$gatewayId',
        params: { gatewayId: g.id },
      });
      continue;
    }
    out.push({
      id: `gw-${g.id}`,
      tone: 'err',
      title: `${gatewayName(g)} is offline`,
      detail: 'Nothing heard from it for more than two minutes. Its nodes cannot be heard either.',
      check: 'Its power and network cable; then its serial log.',
      to: '/gateways/$gatewayId',
      params: { gatewayId: g.id },
    });
  }
  for (const n of nodeViews(devices, reg)) {
    // One that joined waits for two intervals before it counts as offline;
    // one restarting with new firmware has ten minutes (then it went back).
    const back = restarting(n);
    const since = n.device.offlineSince ? new Date(n.device.offlineSince).getTime() : 0;
    // Behind an offline gateway it cannot be heard: that gateway is the problem.
    const g = servingGateway(n, gateways);
    const heard = !g || gatewayOnline(g);
    if (heard && nodeLiveness(n, iv) === 'offline' && (!back || Date.now() - since > RESTART_MS)) {
      out.push({
        id: `offline-${n.device.id}`,
        tone: 'err',
        title: `${n.name} is offline`,
        detail: back
          ? 'It restarted to install new firmware and has not come back.'
          : n.device.lastSeenAt
            ? `No reading for three of its intervals (${iv} s each).`
            : `Nothing heard since it joined, more than two of its intervals ago (${iv} s each).`,
        check: 'Its battery and whether it is in range; its LED blinks blue while it searches.',
        to: '/nodes/$nodeId',
        params: { nodeId: n.device.id },
      });
    }
    const r = latest.find((l) => l.deviceId === n.device.id)?.reading;
    if (r?.batteryMv != null && r.batteryMv < BATTERY_LOW_MV && !r.charging) {
      out.push({
        id: `battery-${n.device.id}`,
        tone: 'warn',
        title: `${n.name}: battery low`,
        detail: `${(r.batteryMv / 1000).toFixed(2)} V and not charging.`,
        check: 'Charge it over USB.',
        to: '/nodes/$nodeId',
        params: { nodeId: n.device.id },
      });
    }
  }
  for (const p of pending.filter((x) => x.claimState === 'pending_admin')) {
    out.push({
      id: `pending-${p.eui64}`,
      tone: 'warn',
      title: 'A node waits for approval',
      detail: `EUI-64 ${p.eui64} asked to join.`,
      check: 'Compare its key fingerprint with the node, then approve or block it.',
      to: '/nodes/add',
    });
  }
  if (net?.rekey) {
    const behind = (devices ?? []).filter((d) => d.keyIndex != null && d.keyIndex !== net.keyIndex);
    out.push({
      id: 'rekey',
      tone: 'warn',
      title: 'The network keys are changing',
      detail: `${plural(behind.length, 'node')} not on key index ${net.keyIndex} yet.`,
      check: 'A node that stays behind is not reporting; it gets the keys when it is heard again.',
      to: '/network/security',
    });
  }
  if (settings && settings.mismatch.length > 0) {
    out.push({
      id: 'mismatch',
      tone: 'err',
      title: 'The gateways were built with different settings',
      detail: settings.mismatch.join('; '),
      check: 'Build and flash every gateway with the same settings file.',
      to: '/network/settings',
    });
  }
  return out;
}

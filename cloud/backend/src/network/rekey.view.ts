// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { MacConfig, NetworkConfigView } from '@opennrplus/shared';
import type { NetworkConfigRow } from '../gateways/network.service.js';

/** The firmware's defaults (firmware/stack/src/mac/config/cfg_defaults.c). */
const SWITCH_S = 300;
const GRACE_S = 600;

/**
 * How long a key change's phases last at the latest (C2: the network's
 * MacConfig.rekey, which the gateway that runs the network takes).
 */
export function rekeyTimes(mac: MacConfig): { switchS: number; graceS: number } {
  return {
    switchS: mac.rekey?.switchS ?? SWITCH_S,
    graceS: mac.rekey?.graceS ?? GRACE_S,
  };
}

/** The network's configuration for the operator and the admin API (no keys). */
export function networkView(c: NetworkConfigRow): NetworkConfigView {
  const { switchS, graceS } = rekeyTimes(c.mac);
  // As the gateway that runs the network reports it (J3, K2).
  const rekey = c.rekey
    ? {
        phase: c.rekey.phase,
        since: c.rekey.phaseAt,
        endsAt: new Date(
          c.rekey.phaseAt.getTime() + (c.rekey.phase === 'handing_out' ? switchS : graceS) * 1000,
        ),
        reason: c.rekey.reason,
      }
    : null;
  return {
    networkId: c.networkId ?? 0,
    version: c.version,
    channel: c.channel,
    reportIntervalS: c.reportIntervalS,
    mac: c.mac,
    joinKeyFingerprint: c.joinKeyFingerprint,
    keyIndex: c.keyIndex,
    rekey,
    ownerGatewayId: c.ownerGatewayId,
    stateAt: c.stateAt,
    nodes: c.nodes,
    rekeyRequests: c.rekeyRequests,
  };
}

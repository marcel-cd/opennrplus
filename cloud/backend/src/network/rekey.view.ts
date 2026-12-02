// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NetworkConfigView } from '@opennrplus/shared';
import type { NetworkConfigRow } from '../gateways/network.service.js';

/** The firmware's defaults (firmware/stack/src/mac/config/cfg_defaults.c). */
const SWITCH_S = 300;
const GRACE_S = 600;

/** How long the rekey's phases last (C2: the network's `rekey.*` keys). */
export function rekeyTimes(mac: Record<string, number>): { switchS: number; graceS: number } {
  return {
    switchS: mac['rekey.switch_s'] ?? SWITCH_S,
    graceS: mac['rekey.grace_s'] ?? GRACE_S,
  };
}

/** The network's configuration for the operator and the admin API (no keys). */
export function networkView(c: NetworkConfigRow): NetworkConfigView {
  const { switchS, graceS } = rekeyTimes(c.mac);
  const rekey = c.rekey
    ? {
        phase: c.rekey.phase,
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
  };
}

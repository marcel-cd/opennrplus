// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// The gateway's airtime profiles (plan 4.7): GatewayStatus.airtime of
// proto/cloud-uplink_001.proto, decoded to the shape AirtimeProfileReport
// (entities/network-config.ts) validates.

import type { AirtimeProfileReport } from '../entities/network-config.js';
import type { onrp } from '../proto/generated/uplinks.js';

export function decodeAirtime(a: onrp.cloud.IAirtimeProfiles): AirtimeProfileReport[] {
  return (a.profiles ?? []).map((p) => ({
    id: p.id ?? 0,
    name: p.name ?? '',
    label: p.label ?? '',
    tunable: p.tunable ?? 0,
    repetition: p.repetition ?? 0,
    length: p.length ?? 0,
    listenEvery: p.listenEvery ?? 0,
    alwaysListen: p.alwaysListen ?? false,
  }));
}

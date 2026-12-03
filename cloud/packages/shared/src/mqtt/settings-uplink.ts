// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { GatewaySettingsReport, SettingKey } from '../entities/settings.js';
import type { onrp } from '../proto/generated/uplinks.js';

/**
 * A gateway's settings (plan 4.10b, gw/settings): the radio's parts and
 * the host's, merged by protobuf (proto/settings_001.proto).
 */
function key(k: onrp.settings.IKey): SettingKey {
  return {
    name: k.name ?? '',
    initial: k.initial ?? 0,
    value: k.value ?? 0,
    min: k.min ?? 0,
    max: k.max ?? 0,
    allowed: [...(k.allowed ?? [])],
  };
}

export function decodeGatewaySettings(s: onrp.settings.ISettings): GatewaySettingsReport {
  const f = s.fixed;
  return {
    confName: s.confName ?? '',
    hostConfName: s.hostConfName ?? '',
    fixed: f
      ? {
          mcs: f.mcs ?? 0,
          partLen: f.partLen ?? 0,
          door: f.door ?? 0,
          security: f.security ?? 0,
          rxMaxLen: f.rxMaxLen ?? 0,
          sduMax: f.sduMax ?? 0,
          txBufs: f.txBufs ?? 0,
          rxBufs: f.rxBufs ?? 0,
        }
      : null,
    keys: (s.keys ?? []).map(key).filter((k) => k.name !== ''),
    app: (s.app ?? []).map(key).filter((k) => k.name !== ''),
  };
}

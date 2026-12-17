// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { SETTING_KEYS, SETTINGS_FILE, takenLines } from './settings';

describe('the settings', () => {
  it('the keys `set` takes, from the stack’s key table', () => {
    expect(SETTING_KEYS.slice(0, 3)).toEqual(['mcs', 'part', 'door']);
    expect(SETTING_KEYS).toContain('mesh.orphan_hold_s');
    expect(SETTING_KEYS).toContain('keepalive.ul_period_s');
    expect(SETTING_KEYS).toContain('radio.tx_power_dbm');
    expect(SETTING_KEYS).not.toContain('version');
  });

  it('the settings file’s lines the simulator takes', () => {
    const t = takenLines(SETTINGS_FILE.text);
    expect(t).toContain('CONFIG_ONRP_NET_MCS=3');
    expect(t.some((l) => l.startsWith('CONFIG_ONRP_CFG_KEEPALIVE_UL_PERIOD_S='))).toBe(true);
    expect(t.some((l) => l.startsWith('CONFIG_ONRP_GW_'))).toBe(false);
  });
});

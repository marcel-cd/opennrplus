// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The settings file every run starts with: the project's own
// (firmware/conf/dev.conf), as the firmware is built with it, bundled at
// the build. The engine takes its network part (MCS, part length, door,
// the runtime settings' initial values); `set` lines go on top.

import devConf from '../../../../firmware/conf/dev.conf?raw';
import cfgKeys from '../../../../firmware/stack/src/mac/config/cfg_keys.c?raw';

export const SETTINGS_FILE = { name: 'dev.conf', text: devConf };

/** The lines of the settings file the simulator takes (CONFIG_ONRP_NET_*, _CFG_*). */
export function takenLines(text: string): string[] {
  return text
    .split('\n')
    .map((l) => l.trim())
    .filter((l) => /^CONFIG_ONRP_(NET_(MCS|PART_LEN|DOOR)|CFG_[A-Z0-9_]+)=/.test(l));
}

/**
 * The keys `set` takes: mcs, part, door, and the stack's runtime settings
 * by the names of its key table (cfg_keys.c). The airtime profiles' keys
 * (airtime.<profile>.<field>) are taken too.
 */
export function settingKeys(src: string): string[] {
  const keys = [...src.matchAll(/(?:KEY\(|\{)"([a-z0-9_]+\.[a-z0-9_.]+)"/g)].map((m) => m[1]!);
  return ['mcs', 'part', 'door', ...new Set(keys)];
}

export const SETTING_KEYS = settingKeys(cfgKeys);

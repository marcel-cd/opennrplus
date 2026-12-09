// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import $protobuf from 'protobufjs/minimal.js';
import type { MacConfig } from '../entities/mac-config.js';
import { macGroups } from '../entities/mac-config.js';
import type { AppSettings, GatewaySettingsReport, MacSettings } from '../entities/settings.js';
import { onrp } from '../proto/generated/uplinks.js';

/**
 * A gateway's settings (plan 4.10b, 4.5d-3a; gw/settings): the radio's
 * parts and the host's, merged by protobuf (proto/settings_001.proto) —
 * each singular field in one part, the coded lists added up.
 */

const OBJ = { enums: Number, longs: Number } as const;

function mac(m: onrp.cfg.IMacConfig | null | undefined): MacConfig {
  if (!m) return {};
  const o = onrp.cfg.MacConfig.toObject(onrp.cfg.MacConfig.fromObject(m), OBJ);
  // proto3 leaves out a scalar equal to 0: the default profile (id 0) and a
  // value 0 come without the field.
  if (o.airtime) {
    o.airtime = o.airtime.map((a: onrp.cfg.IAirtime) => ({
      profile: a.profile ?? 0,
      field: a.field ?? 0,
      value: a.value ?? 0,
    }));
  }
  return o;
}

/**
 * A MacConfig field by its numbers (onrp.cfg.Coded: group in MacConfig,
 * field in the group), resolved by the protobuf itself: a message with
 * only that field set, decoded. Null: no such field in this generation.
 */
export function macFieldByNumber(group: number, field: number): [string, string] | null {
  const w = $protobuf.Writer.create();
  w.uint32((group << 3) | 2)
    .fork()
    .uint32(field << 3)
    .uint32(1)
    .ldelim();
  const o = onrp.cfg.MacConfig.toObject(onrp.cfg.MacConfig.decode(w.finish()), OBJ);
  for (const [g, fields] of macGroups(o)) {
    for (const f of Object.keys(fields)) return [g, f];
  }
  return null;
}

function coded(list: onrp.cfg.ICoded[] | null | undefined): MacSettings['coded'] {
  const out: MacSettings['coded'] = {};
  for (const c of list ?? []) {
    const at = macFieldByNumber(c.group ?? 0, c.field ?? 0);
    if (!at) continue;
    out[at[0]] = { ...out[at[0]], [at[1]]: [...(c.values ?? [])] };
  }
  return out;
}

function app(a: onrp.settings.IAppConfig | null | undefined): AppSettings['initial'] {
  return a ? onrp.settings.AppConfig.toObject(onrp.settings.AppConfig.fromObject(a), OBJ) : {};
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
    mac: s.macMax
      ? {
          initial: mac(s.macInitial),
          value: mac(s.macValue),
          min: mac(s.macMin),
          max: mac(s.macMax),
          coded: coded(s.macCoded),
        }
      : null,
    nodeMacConfigMax: s.nodeMacConfigMax ? s.nodeMacConfigMax : null,
    app: s.appMax
      ? {
          initial: app(s.appInitial),
          value: app(s.appValue),
          min: app(s.appMin),
          max: app(s.appMax),
        }
      : null,
  };
}

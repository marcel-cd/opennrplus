// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The downlinks' shapes on the wire (`onrp.cloud.DownlinkEnvelope`, the
// `_001` generation), from what the backend holds: the publisher
// (mqtt-publisher.service.ts) sends them.

import type { DeviceRosterState, DevicesRosterPayload } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';

const ROSTER_STATE: Record<DeviceRosterState, onrp.cloud.DeviceRosterEntry.State> = {
  joined: onrp.cloud.DeviceRosterEntry.State.STATE_JOINED,
  known: onrp.cloud.DeviceRosterEntry.State.STATE_KNOWN,
  approved: onrp.cloud.DeviceRosterEntry.State.STATE_APPROVED,
  blocked: onrp.cloud.DeviceRosterEntry.State.STATE_BLOCKED,
};

/**
 * A node's join record for the gateway that asked for it, or
 * word that the cloud has none.
 */
export type NodeRecordDownlink =
  | { eui64Hex: string; none: true }
  | {
      eui64Hex: string;
      /** As a gateway reported it; the cloud does not read it. */
      joinRecord: Uint8Array;
      /** P-256 x || y (K1); null: the registry has none. */
      publicKey: Uint8Array | null;
      longRdId: number;
      hwModel: number;
    };

export function rosterToProto(payload: DevicesRosterPayload): onrp.cloud.IDevicesRoster {
  return {
    networkUuid: payload.networkId,
    generatedAt: dateToTimestamp(payload.generatedAt),
    devices: payload.devices.map((d) => ({
      eui64: hexToBytes(d.eui64Hex),
      serial: d.serial ?? '',
      // 0 = unspecified / none yet.
      hwModel: d.hwModel ?? 0,
      longRdId: d.longRdId ?? 0,
      state: ROSTER_STATE[d.state],
      keyFp: d.keyFpHex ? hexToBytes(d.keyFpHex) : new Uint8Array(0),
    })),
  };
}

export function nodeRecordToProto(r: NodeRecordDownlink): onrp.cloud.INodeRecord {
  const eui64 = hexToBytes(r.eui64Hex);
  return 'none' in r
    ? { eui64, none: true }
    : {
        eui64,
        joinRecord: r.joinRecord,
        ...(r.publicKey ? { publicKey: r.publicKey } : {}),
        longRdId: r.longRdId,
        hwModel: r.hwModel,
      };
}

export function hexToBytes(hex: string): Uint8Array {
  return new Uint8Array(Buffer.from(hex, 'hex'));
}

export function dateToTimestamp(d: Date): { seconds: number; nanos: number } {
  const ms = d.getTime();
  return { seconds: Math.floor(ms / 1000), nanos: (ms % 1000) * 1e6 };
}

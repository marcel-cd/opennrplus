// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device } from '@opennrplus/shared';
import type { DeviceRow } from '../db/schema/devices.js';

/**
 * A `devices` row as the API and the realtime channel show it. The gateway
 * its data comes through is the one its last report came by; before its
 * first report, the one that admitted it (`admittedBy`, when the caller
 * read it). Commands take the same way (device-data.service.ts).
 */
export function toDevice(r: DeviceRow, admittedBy: string | null = null): Device {
  return {
    id: r.id as Device['id'],
    code: r.code,
    name: r.name,
    battery: r.battery,
    signal: r.signal,
    firmware: r.firmware,
    firmwareBuild: r.firmwareBuild,
    hwModel: r.hwModel,
    lastSeenAt: r.lastSeenAt,
    offlineSince: r.offlineSince,
    servedByGatewayId: r.servedByGatewayId ?? admittedBy,
    lastHopCount: r.lastHopCount,
    lastDelayMs: r.lastDelayMs,
    reportedAt: r.reportedAt,
    txPowerToParentDbm: r.txPowerToParentDbm,
    parentPathLossDb: r.parentPathLossDb,
    ackBroadcastTxPowerDbm: r.ackBroadcastTxPowerDbm,
    keyIndex: r.keyIndex,
    createdAt: r.createdAt,
    updatedAt: r.updatedAt,
  };
}

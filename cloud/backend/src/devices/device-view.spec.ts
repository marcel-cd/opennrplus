// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import type { DeviceRow } from '../db/schema/devices.js';
import { toDevice } from './device-view.js';

const SERVING = '7f1c2a8e-5d6b-4c3a-9e2f-1b0a9c8d7e6f';
const ADMITTING = '0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d';

const row: DeviceRow = {
  id: '11111111-2222-4333-8444-555555555555',
  code: '128567378726f2b2',
  name: null,
  battery: 0,
  signal: 0,
  firmware: '0.1.0+0',
  firmwareBuild: '1a12a63',
  hwModel: 64,
  lastSeenAt: null,
  offlineSince: null,
  servedByGatewayId: null,
  lastHopCount: null,
  lastDelayMs: null,
  reportedAt: null,
  txPowerToParentDbm: null,
  parentPathLossDb: null,
  ackBroadcastTxPowerDbm: null,
  keyIndex: null,
  releasedAt: null,
  createdAt: new Date('2026-12-08T08:00:00Z'),
  updatedAt: new Date('2026-12-08T08:00:00Z'),
};

describe('a device as the API shows it: the gateway its data comes through', () => {
  it('the one its last report came by', () => {
    expect(toDevice({ ...row, servedByGatewayId: SERVING }, ADMITTING).servedByGatewayId).toBe(
      SERVING,
    );
  });

  it('before its first report, the one that admitted it', () => {
    expect(toDevice(row, ADMITTING).servedByGatewayId).toBe(ADMITTING);
  });

  it('neither known (that gateway was removed): none', () => {
    expect(toDevice(row).servedByGatewayId).toBeNull();
  });

  it('the row’s release is not shown', () => {
    expect(toDevice(row)).not.toHaveProperty('releasedAt');
  });
});

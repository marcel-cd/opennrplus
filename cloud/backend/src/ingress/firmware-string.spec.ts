// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { DeviceStatusUplink, GatewayStatusUplink } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';

// Both uplink sites that quote a `firmware` string share one regex.
const baseDeviceStatus = { ts: '2026-05-13T07:00:00Z', battery: 50, signal: 3 };
const baseGatewayStatus = {
  ts: '2026-05-13T07:00:00Z',
  gatewayCode: 'GW-EFRDEV',
  uptimeSec: 60,
  nodeCount: 0,
  meshDepth: 0,
};

const accepted = [
  '0.1.0',
  '1.2.3-rc.1',
  '0.1.0-dev',
  '0e8b1a0',
  '0e8b1a0-dirty',
  'v0.1.0-3-g0e8b1a0-dirty',
];

const rejected = ['', '   ', 'has space', 'inject\nnewline', '<script>', 'a'.repeat(65)];

describe('firmware build-identifier shape', () => {
  for (const fw of accepted) {
    it(`accepts ${JSON.stringify(fw)} on both uplink sites`, () => {
      expect(DeviceStatusUplink.safeParse({ ...baseDeviceStatus, firmware: fw }).success).toBe(
        true,
      );
      expect(GatewayStatusUplink.safeParse({ ...baseGatewayStatus, firmware: fw }).success).toBe(
        true,
      );
    });
  }

  for (const fw of rejected) {
    it(`rejects ${JSON.stringify(fw)} on both uplink sites`, () => {
      expect(DeviceStatusUplink.safeParse({ ...baseDeviceStatus, firmware: fw }).success).toBe(
        false,
      );
      expect(GatewayStatusUplink.safeParse({ ...baseGatewayStatus, firmware: fw }).success).toBe(
        false,
      );
    });
  }
});

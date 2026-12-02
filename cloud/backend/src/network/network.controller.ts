// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Body, Controller, Get, Inject, Put, UseGuards } from '@nestjs/common';
import {
  NetworkConfigChange,
  type NetworkConfigView,
  NetworkParamsImport,
} from '@opennrplus/shared';
import { PlatformAdminGuard } from '../common/platform-admin.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { NetworkService } from '../gateways/network.service.js';
import { NetworkConfigService } from './network-config.service.js';

/**
 * The network configuration (rule C2, plan 2.4), admin surface (bearer
 * PLATFORM_ADMIN_TOKEN) until the operator UI has it (3.3). Every change
 * goes to all gateways at once.
 */
@Controller('admin/network')
@UseGuards(PlatformAdminGuard)
export class NetworkController {
  constructor(
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(NetworkConfigService) private readonly config: NetworkConfigService,
  ) {}

  @Get()
  async get(): Promise<NetworkConfigView> {
    return view(await this.network.config());
  }

  /** `{"mac": {"beacon.cluster_period_ms": 1000}}`; `null` = back to the default. */
  @Put()
  async change(
    @Body(new ZodValidationPipe(NetworkConfigChange)) change: NetworkConfigChange,
  ): Promise<NetworkConfigView & { gateways: number }> {
    const c = await this.network.changeConfig(change);
    return { ...view(c), gateways: await this.config.publishAll() };
  }

  /** Replace the Network ID and the MAC keys (hex), then push. */
  @Put('keys')
  async importKeys(
    @Body(new ZodValidationPipe(NetworkParamsImport)) p: NetworkParamsImport,
  ): Promise<NetworkConfigView & { gateways: number }> {
    await this.network.importParams({
      networkId: p.networkId,
      macIntegrityKey: Uint8Array.from(Buffer.from(p.macIntegrityKey, 'hex')),
      macCipherKey: Uint8Array.from(Buffer.from(p.macCipherKey, 'hex')),
    });
    return { ...view(await this.network.config()), gateways: await this.config.publishAll() };
  }
}

function view(c: {
  networkId: number | null;
  version: number;
  channel: number;
  mac: Record<string, number>;
  reportIntervalS: number;
  joinKeyFingerprint: string | null;
}): NetworkConfigView {
  return {
    networkId: c.networkId ?? 0,
    version: c.version,
    channel: c.channel,
    reportIntervalS: c.reportIntervalS,
    mac: c.mac,
    joinKeyFingerprint: c.joinKeyFingerprint,
  };
}

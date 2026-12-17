// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Body, Controller, Get, Inject, Put, UseGuards } from '@nestjs/common';
import { NetworkConfigChange, type NetworkConfigView } from '@opennrplus/shared';
import { PlatformAdminGuard } from '../common/platform-admin.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { NetworkService } from '../gateways/network.service.js';
import { SettingsService } from '../gateways/settings.service.js';
import { NetworkConfigService } from './network-config.service.js';
import { networkView } from './rekey.view.js';

/**
 * The network configuration (rule C2), admin surface for tools (bearer
 * PLATFORM_ADMIN_TOKEN). Every change goes to all gateways at once. The
 * network itself lives in its gateway (J3): nothing here sets its ID or keys.
 */
@Controller('admin/network')
@UseGuards(PlatformAdminGuard)
export class NetworkController {
  constructor(
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(NetworkConfigService) private readonly config: NetworkConfigService,
    @Inject(SettingsService) private readonly settings: SettingsService,
  ) {}

  @Get()
  async get(): Promise<NetworkConfigView> {
    return networkView(await this.network.config());
  }

  /** `{"mac": {"beacon": {"clusterPeriodMs": 1000}}}`; `null` = back to the settings file's. */
  @Put()
  async change(
    @Body(new ZodValidationPipe(NetworkConfigChange)) change: NetworkConfigChange,
  ): Promise<NetworkConfigView & { gateways: number }> {
    const now = await this.network.config();
    await this.settings.check(change, now.mac, now.macVersion + 1);
    const c = await this.network.changeConfig(change);
    return { ...networkView(c), gateways: await this.config.publishAll() };
  }
}

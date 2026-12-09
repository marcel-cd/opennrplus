// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Body, Controller, Get, HttpCode, Inject, Post, Put, UseGuards } from '@nestjs/common';
import {
  type AirtimeProfileView,
  NetworkConfigChange,
  type NetworkConfigView,
  type NetworkSettingsView,
} from '@opennrplus/shared';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { AirtimeService } from '../gateways/airtime.service.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { NetworkService } from '../gateways/network.service.js';
import { SettingsService } from '../gateways/settings.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { NetworkConfigService } from './network-config.service.js';
import { RekeyService } from './rekey.service.js';
import { networkView } from './rekey.view.js';

/**
 * The network's configuration for the operator (plan 3.3, rule C2): read,
 * change (every gateway gets the new version at once), change the MAC
 * keys (plan 5.5). Each change audited. The admin API (`admin/network`)
 * stays for tools.
 */
@Controller('network')
@UseGuards(OperatorGuard)
export class NetworkOperatorController {
  constructor(
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(NetworkConfigService) private readonly config: NetworkConfigService,
    @Inject(RekeyService) private readonly rekey: RekeyService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(AirtimeService) private readonly airtime: AirtimeService,
    @Inject(SettingsService) private readonly settings: SettingsService,
  ) {}

  @Get()
  async get(): Promise<NetworkConfigView> {
    return networkView(await this.network.config());
  }

  /** The gateways' airtime profiles (plan 4.7): the configuration sets their fields by id (onrp.cfg.Airtime). */
  @Get('airtime')
  async airtimeProfiles(): Promise<AirtimeProfileView[]> {
    return this.airtime.profiles();
  }

  /** What the gateways were built with (plan 4.10b): the keys, the file's values, the ranges. */
  @Get('settings')
  async networkSettings(): Promise<NetworkSettingsView> {
    return this.settings.view();
  }

  @Put()
  async change(
    @OperatorId() userId: string,
    @Body(new ZodValidationPipe(NetworkConfigChange)) change: NetworkConfigChange,
  ): Promise<NetworkConfigView & { gateways: number }> {
    const now = await this.network.config();
    await this.settings.check(change, now.mac, now.macVersion + 1);
    const c = await this.network.changeConfig(change);
    await this.audit.record({
      gatewayId: null,
      event: 'network_config_changed',
      detail: { change, version: c.version, actorUserId: userId },
    });
    const gateways = await this.config.publishAll();
    this.realtime.publishCacheInvalidate(['network']);
    return { ...networkView(c), gateways };
  }

  @Post('rekey')
  @HttpCode(202)
  async startRekey(@OperatorId() userId: string): Promise<NetworkConfigView> {
    const c = await this.rekey.start('the operator', userId);
    return networkView(c ?? (await this.network.config()));
  }
}

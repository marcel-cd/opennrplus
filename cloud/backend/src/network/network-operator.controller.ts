// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  Body,
  ConflictException,
  Controller,
  Get,
  HttpCode,
  Inject,
  Post,
  Put,
  UseGuards,
} from '@nestjs/common';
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
import { networkView } from './rekey.view.js';

/**
 * The network's configuration for the operator (rule C2): read,
 * change (every gateway gets the new version at once), ask the gateway
 * that runs the network for new MAC keys (J3, K2). Each change audited.
 * The admin API (`admin/network`) stays for tools.
 */
@Controller('network')
@UseGuards(OperatorGuard)
export class NetworkOperatorController {
  constructor(
    @Inject(NetworkService) private readonly network: NetworkService,
    @Inject(NetworkConfigService) private readonly config: NetworkConfigService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(AirtimeService) private readonly airtime: AirtimeService,
    @Inject(SettingsService) private readonly settings: SettingsService,
  ) {}

  @Get()
  async get(): Promise<NetworkConfigView> {
    return networkView(await this.network.config());
  }

  /** The gateways' airtime profiles: the configuration sets their fields by id (onrp.cfg.Airtime). */
  @Get('airtime')
  async airtimeProfiles(): Promise<AirtimeProfileView[]> {
    return this.airtime.profiles();
  }

  /** What the gateways were built with: the keys, the file's values, the ranges. */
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

  /**
   * New keys (K2): the gateway that runs the network changes them when its
   * NetworkConfig counts one more request; the phases it reports show.
   */
  @Post('rekey')
  @HttpCode(202)
  async requestRekey(@OperatorId() userId: string): Promise<NetworkConfigView> {
    const requests = await this.network.requestRekey();
    if (requests == null) {
      throw new ConflictException('no gateway runs the network yet: add one first');
    }
    const owner = (await this.network.config()).ownerGatewayId;
    await this.audit.record({
      gatewayId: owner,
      event: 'network_rekey',
      detail: { phase: 'requested', requests, actorUserId: userId },
    });
    if (owner) await this.config.publishFor(owner);
    this.realtime.publishCacheInvalidate(['network']);
    return networkView(await this.network.config());
  }
}

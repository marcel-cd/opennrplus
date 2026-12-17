// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { DbModule } from '../db/db.module.js';
import { MqttPublisherModule } from '../ingress/mqtt-publisher.module.js';
import { GatewayAddingController } from './adding.controller.js';
import { GatewayAddingService } from './adding.service.js';
import { AirtimeService } from './airtime.service.js';
import { GatewayAuditService } from './audit.service.js';
import { BrokerSessionService } from './broker-session.service.js';
import { CertRenewalService } from './cert-renewal.service.js';
import { GatewaysController } from './gateways.controller.js';
import { GatewaysService } from './gateways.service.js';
import { LanAnnounceService } from './lan-announce.service.js';
import { NetworkService } from './network.service.js';
import { PairingCodesService } from './pairing-codes.service.js';
import { PkiService } from './pki.service.js';
import { RevocationService } from './revocation.service.js';
import { SettingsService } from './settings.service.js';

@Module({
  // The publisher: a released gateway's retained messages are cleared.
  imports: [DbModule, MqttPublisherModule],
  controllers: [GatewayAddingController, GatewaysController],
  providers: [
    GatewaysService,
    GatewayAddingService,
    PairingCodesService,
    LanAnnounceService,
    PkiService,
    RevocationService,
    BrokerSessionService,
    CertRenewalService,
    GatewayAuditService,
    NetworkService,
    AirtimeService,
    SettingsService,
  ],
  // The ingress uses the fingerprint lookup + audit and stores the airtime
  // profiles; the JRC the network keys.
  exports: [GatewaysService, GatewayAuditService, NetworkService, AirtimeService, SettingsService],
})
export class GatewaysModule {}

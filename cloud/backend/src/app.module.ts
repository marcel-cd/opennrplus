// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { LoggerModule } from 'nestjs-pino';
import { AuthModule } from './auth/auth.module.js';
import { env } from './config/env.js';
import { DbModule } from './db/db.module.js';
import { DevicesModule } from './devices/devices.module.js';
import { DiagnosticsModule } from './diagnostics/diagnostics.module.js';
import { FirmwareModule } from './firmware/firmware.module.js';
import { GatewayUpdateModule } from './gateway-update/gateway-update.module.js';
import { GatewaysModule } from './gateways/gateways.module.js';
import { HealthModule } from './health/health.module.js';
import { MqttIngressModule } from './ingress/mqtt-ingress.module.js';
import { LabRegistryModule } from './lab-registry/lab-registry.module.js';
import { NetworkModule } from './network/network.module.js';
import { NodesModule } from './nodes/nodes.module.js';
import { RealtimeModule } from './realtime/realtime.module.js';
import { SecretsModule } from './secrets/secrets.module.js';

@Module({
  imports: [
    LoggerModule.forRoot({
      pinoHttp: {
        level: env.LOG_LEVEL,
        transport:
          env.NODE_ENV === 'development'
            ? { target: 'pino-pretty', options: { singleLine: true } }
            : undefined,
        redact: ['req.headers.authorization', 'req.headers.cookie'],
      },
    }),
    DbModule,
    SecretsModule,
    AuthModule,
    RealtimeModule,
    HealthModule,
    GatewaysModule,
    NetworkModule,
    DiagnosticsModule,
    LabRegistryModule,
    MqttIngressModule,
    NodesModule,
    DevicesModule,
    FirmwareModule,
    GatewayUpdateModule,
  ],
})
export class AppModule {}

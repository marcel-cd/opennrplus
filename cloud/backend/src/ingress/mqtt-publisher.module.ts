// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Module } from '@nestjs/common';
import { MqttPublisherService } from './mqtt-publisher.service.js';

/** The downlink publisher on its own, so the node registry can use it
 * while the ingress uses the registry. */
@Module({
  providers: [MqttPublisherService],
  exports: [MqttPublisherService],
})
export class MqttPublisherModule {}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { DecodedCommandResult } from '@opennrplus/shared/mqtt/encoding';
import { MqttPublisherService } from './mqtt-publisher.service.js';

/**
 * What became of a confirmed message to a node: the gateway's
 * DeviceCommandResult on `tb/<gw>/dev/<eui64>/sent`, with the reference
 * the publisher gave the message. A node app's own message: its backend is
 * told on `app/<eui64>/sent` (doc/cloud/app-messages.org). One of the
 * backend's own commands: a log line. Nothing is stored.
 */
@Injectable()
export class CommandResultService {
  private readonly log = new Logger('CommandResult');

  constructor(@Inject(MqttPublisherService) private readonly publisher: MqttPublisherService) {}

  /** A result from the gateway `gatewayCode` for the node `eui64Hex`. */
  onResult(gatewayCode: string, eui64Hex: string, r: DecodedCommandResult): void {
    const what = r.delivered ? 'delivered' : 'not delivered';
    const sent = this.publisher.refs.take(r.ref, eui64Hex, gatewayCode);
    if (!sent) {
      // Older than ten minutes, from before a restart of the backend, or
      // told a second time.
      this.log.debug(`${what}: reference ${r.ref} for ${eui64Hex} via ${gatewayCode} not known`);
      return;
    }
    if (sent.app) {
      this.publisher.publishAppSent(eui64Hex, r.delivered, sent.correlationData);
      this.log.debug(`app/${eui64Hex}/sent: ${what} (reference ${r.ref})`);
      return;
    }
    this.log.log(`command ${r.ref} to ${eui64Hex} via ${gatewayCode}: ${what}`);
  }
}

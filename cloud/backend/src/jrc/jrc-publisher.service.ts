// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { topics } from '@opennrplus/shared';
import { Inject, Injectable, Logger } from '@nestjs/common';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';

/**
 * MQTT v5 `content-type` for OSCORE-protected payloads. RFC 8152 doesn't
 * register a media type for COSE_Encrypt0 specifically, so we use
 * `application/cose` with the parameter convention adopted by several
 * IETF drafts.
 */
export const OSCORE_CONTENT_TYPE = 'application/cose; cose-type="cose-encrypt0"';

/**
 * Thin wrapper over `MqttPublisherService.publishOpaque` that pins the
 * OSCORE content-type and computes the `cojp_cmd` topic from
 * `(gatewayCode, eui64)`. Kept separate from the publisher so the JRC
 * service can mock it cheaply in unit tests.
 */
@Injectable()
export class JrcPublisherService {
  private readonly log = new Logger('JrcPublisher');

  constructor(@Inject(MqttPublisherService) private readonly publisher: MqttPublisherService) {}

  /**
   * Publish an OSCORE-protected `JoinResponse` to the leaf via its
   * gateway. The MQTT topic carries the 16-hex EUI-64 since the leaf
   * has no `device_code` yet (the cloud assigns one only when the
   * claim transitions to `committed`).
   */
  publish(gatewayCode: string, eui64: Uint8Array, oscoreBytes: Uint8Array): void {
    const eui64Hex = bytesToHex(eui64);
    const topic = topics.cojpDownlink(gatewayCode, eui64Hex);
    this.publisher.publishOpaque(topic, oscoreBytes, OSCORE_CONTENT_TYPE);
    this.log.debug(`cojp_cmd → ${topic} (${oscoreBytes.length} bytes)`);
  }
}

function bytesToHex(b: Uint8Array): string {
  return Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
}

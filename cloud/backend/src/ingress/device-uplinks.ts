// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Logger } from '@nestjs/common';
import {
  DeviceStatusUplink,
  NodeInfoUplink,
  NodeUpdateUplink,
  type ParsedTopic,
} from '@opennrplus/shared';
import type { DecodedUplink } from '@opennrplus/shared/mqtt/encoding';
import type { NodeUpdateService } from '../firmware/node-update.service.js';
import type { AppMessagesService } from './app-messages.service.js';
import type { CommandResultService } from './command-result.service.js';
import type { NodeDataService } from './node-data.service.js';
import type { NodeLookup } from './node-lookup.js';
import { decodedToRaw } from './uplink-raw.js';

/** The uplink as the ingress hands it on: its gateway is checked. */
export interface NodeUplink {
  parsed: ParsedTopic;
  topic: string;
  /** The payload's length, for the note of a shed frame. */
  bytes: number;
  gatewayId: string;
}

/**
 * The nodes' uplinks (`tb/<gw>/dev/<eui64>/...`), each to the service that
 * keeps it: a status or sensor report, the node's info, an event, its word
 * on an update, its app's own message — all of a joined node only (a
 * frame without one is shed, NodeLookup) — and the gateway's word on what
 * became of a message to the node. What the gateway told of a frame's way
 * (`link`: hops, delay) goes along.
 */
export class DeviceUplinks {
  constructor(
    private readonly nodes: NodeLookup,
    private readonly nodeData: NodeDataService,
    private readonly nodeUpdate: NodeUpdateService,
    private readonly apps: AppMessagesService,
    private readonly results: CommandResultService,
    private readonly log: Logger,
  ) {}

  async handle(up: NodeUplink, decoded: DecodedUplink): Promise<void> {
    const { parsed, gatewayId } = up;
    const eui64Hex = parsed.eui64Hex;
    if (!eui64Hex) return;
    const link = decoded.link;

    if (decoded.kind === 'dev/sent') {
      // By its reference alone: the node need not be looked up.
      this.results.onResult(parsed.gatewayCode, eui64Hex, decoded.data);
      return;
    }
    if (decoded.kind === 'dev/status') {
      const v = DeviceStatusUplink.safeParse(decodedToRaw(decoded));
      if (!v.success) {
        this.log.warn(`invalid dev/status payload: ${v.error.message}`);
        return;
      }
      const device = await this.joined(up);
      if (device) await this.nodeData.onStatus(device.id, gatewayId, v.data, link);
      return;
    }
    if (decoded.kind === 'dev/app') {
      const device = await this.joined(up);
      if (device) {
        await this.apps.up(device.id, gatewayId, eui64Hex, decoded.data.message, link);
      }
      return;
    }
    if (decoded.kind === 'dev/info') {
      const v = NodeInfoUplink.safeParse(decodedToRaw(decoded));
      if (!v.success) {
        this.log.warn(`invalid node info: ${v.error.message}`);
        return;
      }
      const device = await this.joined(up);
      if (device) await this.nodeData.onInfo(device.id, gatewayId, v.data, link);
      return;
    }
    if (decoded.kind === 'dev/update') {
      const v = NodeUpdateUplink.safeParse(decodedToRaw(decoded));
      const device = v.success ? await this.joined(up) : null;
      if (device && v.success) await this.nodeUpdate.onReport(device.id, v.data);
      return;
    }
    if (decoded.kind === 'dev/sensor') {
      const device = await this.joined(up);
      if (device) await this.nodeData.onSensor(device.id, gatewayId, decoded.data, link);
      return;
    }
    if (decoded.kind === 'dev/node-event') {
      const device = await this.joined(up);
      if (!device) return;
      const gateway = { id: gatewayId, code: parsed.gatewayCode };
      await this.nodeData.onEvent(device.id, gateway, eui64Hex, decoded.data);
    }
  }

  private joined(up: NodeUplink) {
    return this.nodes.joined(up.parsed, up.topic, up.bytes);
  }
}

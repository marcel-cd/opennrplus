// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Logger } from '@nestjs/common';
import { DiagUplink, type ParsedTopic } from '@opennrplus/shared';
import type { DecodedUplink } from '@opennrplus/shared/mqtt/encoding';
import { and, eq, isNull } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { devices } from '../db/schema/devices.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import type { DiagnosticsService } from '../diagnostics/diagnostics.service.js';
import { registryDeviceCode } from '../nodes/registry-code.js';
import { DropLog, describeEui } from './drop-log.js';
import { decodedToRaw } from './uplink-raw.js';

export interface DeviceCacheEntry {
  id: string;
  code: string;
}

/**
 * Which joined device is behind a node's identity EUI in a topic, by the
 * registry, cached; and a diagnostics report, which needs it. A frame of a node without one is shed (no
 * auto-provisioning: the gateway's report of the join makes the device,
 * 3.4b) and noted at most once a minute per node.
 */
export class NodeLookup {
  private readonly byEui = new Map<string, DeviceCacheEntry>();
  private readonly dropped = new DropLog(60_000);

  constructor(
    private readonly db: Db,
    private readonly diagnostics: DiagnosticsService,
    private readonly log: Logger,
  ) {}

  /** The node's device, or null — shed and noted. */
  async joined(
    parsed: ParsedTopic,
    topic: string,
    bytes: number,
  ): Promise<DeviceCacheEntry | null> {
    const eui64Hex = parsed.eui64Hex ?? '';
    const device = await this.byEuiHex(eui64Hex);
    if (device) this.diagnostics.seenNode(device.id, parsed.gatewayCode, eui64Hex);
    if (!device && this.dropped.shouldLog(eui64Hex)) {
      this.log.log(
        `drop: gateway ${parsed.gatewayCode}, node ${describeEui(eui64Hex)} has no joined ` +
          `device — ${topic}, ${bytes} B (next note for it in 60 s)`,
      );
    }
    return device;
  }

  /** A Report of a diagnostics round (plan 6.3b): live only, nothing stored. */
  async diag(
    parsed: ParsedTopic,
    topic: string,
    bytes: number,
    gatewayId: string,
    decoded: Extract<DecodedUplink, { kind: 'gw/diag' | 'dev/diag' }>,
  ): Promise<void> {
    const v = DiagUplink.safeParse(decodedToRaw(decoded));
    if (!v.success) {
      this.log.warn(`invalid diagnostics section: ${v.error.message}`);
      return;
    }
    const gw = { id: gatewayId, code: parsed.gatewayCode };
    if (decoded.kind === 'dev/diag') {
      const device = await this.joined(parsed, topic, bytes);
      if (!device) return;
      this.diagnostics.report(v.data, gw, { id: device.id, eui64Hex: parsed.eui64Hex ?? '' });
    } else {
      this.diagnostics.report(v.data, gw, null);
    }
  }

  /** Drop a node from the cache, e.g. after its release or a new join. */
  forget(eui64Hex: string): void {
    this.byEui.delete(eui64Hex);
  }

  private async byEuiHex(eui64Hex: string): Promise<DeviceCacheEntry | null> {
    const cached = this.byEui.get(eui64Hex);
    if (cached) return cached;
    const [row] = await this.db
      .select({ id: devices.id, code: devices.code })
      .from(nodeRegistry)
      .innerJoin(devices, and(eq(devices.code, registryDeviceCode), isNull(devices.releasedAt)))
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64Hex, 'hex')))
      .limit(1);
    if (!row) return null;
    this.byEui.set(eui64Hex, row);
    return row;
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  type Device,
  DeviceStatusUplink,
  GatewayEventUplink,
  GatewayStatusUplink,
  type ParsedTopic,
  parseTopic,
} from '@opennrplus/shared';
import {
  type DecodedUplink,
  decodeProtobufUplink,
  type GatewayLinkContext,
  isProtobufContentType,
} from '@opennrplus/shared/mqtt/encoding';
import {
  forwardRef,
  Inject,
  Injectable,
  Logger,
  type OnModuleDestroy,
  type OnModuleInit,
} from '@nestjs/common';
import { and, eq, isNull } from 'drizzle-orm';
import mqtt, { type MqttClient } from 'mqtt';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { deviceTelemetry } from '../db/schema/device-telemetry.js';
import { devices } from '../db/schema/devices.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { JrcService } from '../jrc/jrc.service.js';
import { JrcMgmtService } from '../jrc/jrc-mgmt.service.js';
import { JrcPublisherService } from '../jrc/jrc-publisher.service.js';
import { peekCoapHeader } from '../jrc/oscore-codec.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';

interface DeviceCacheEntry {
  id: string;
  code: string;
}

const COAP_ACK = 2;

/**
 * Subscribes to the gateways' uplinks (`_001` wire, `@opennrplus/shared/mqtt`):
 *   tb/{gw}/gw/status             gateway heartbeat
 *   tb/{gw}/gw/event              gateway lifecycle frame
 *   tb/{gw}/dev/{eui64}/status    node status report
 *   tb/{gw}/dev/{eui64}/cojp      CoJP Join_Request / management response
 *
 * The `{eui64}` segment is the node's identity EUI; a frame whose EUI has
 * no joined device is shed (no auto-provisioning). Node events
 * (`dev/+/event`) are not subscribed: no OpenNR+ event message exists yet
 * (tasks 3.3 / 5.4).
 */
@Injectable()
export class MqttIngressService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('MqttIngress');
  private client: MqttClient | null = null;
  private deviceByEui = new Map<string, DeviceCacheEntry>();

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(GatewayAuditService) private readonly gatewayAudit: GatewayAuditService,
    @Inject(forwardRef(() => JrcService)) private readonly jrc: JrcService,
    @Inject(forwardRef(() => JrcPublisherService))
    private readonly jrcPublisher: JrcPublisherService,
    @Inject(forwardRef(() => JrcMgmtService)) private readonly jrcMgmt: JrcMgmtService,
  ) {}

  async onModuleInit(): Promise<void> {
    this.client = mqtt.connect(env.MQTT_URL, {
      clientId: `${env.MQTT_CLIENT_ID}-${Math.random().toString(36).slice(2, 8)}`,
      username: env.MQTT_USERNAME,
      password: env.MQTT_PASSWORD,
      reconnectPeriod: 5_000,
      // v5: per-message user properties (cert fingerprint) and content-type.
      protocolVersion: 5,
    });

    this.client.on('connect', () => {
      this.log.log(`connected to ${env.MQTT_URL}`);
      this.client?.subscribe(
        ['tb/+/gw/status', 'tb/+/gw/event', 'tb/+/dev/+/status', 'tb/+/dev/+/cojp'],
        (err) => {
          if (err) this.log.error(`subscribe failed: ${err.message}`);
        },
      );
    });
    this.client.on('reconnect', () => this.log.debug('reconnecting…'));
    this.client.on('error', (err) => this.log.error(`mqtt error: ${err.message}`));
    this.client.on('message', (topic, payload, packet) => {
      const props = (
        packet as {
          properties?: {
            userProperties?: Record<string, string | string[]>;
            contentType?: string;
          };
        }
      ).properties;
      // A broker that knows the connection's cert (EMQX) forwards its
      // fingerprint per message; Mosquitto doesn't (see identity check).
      let certFp: string | null = null;
      const rawFp = props?.userProperties?.['cert-fingerprint'];
      if (typeof rawFp === 'string') certFp = rawFp;
      else if (Array.isArray(rawFp) && typeof rawFp[0] === 'string') certFp = rawFp[0];
      this.handleMessage(topic, payload, certFp, props?.contentType ?? null).catch((err) => {
        this.log.error(`handle ${topic} failed: ${(err as Error).message}`);
      });
    });
  }

  async onModuleDestroy(): Promise<void> {
    await new Promise<void>((resolve) => {
      if (!this.client) return resolve();
      this.client.end(false, {}, () => resolve());
    });
  }

  private async handleMessage(
    topic: string,
    payload: Buffer,
    certFingerprint: string | null,
    contentType: string | null,
  ): Promise<void> {
    const parsed = parseTopic(topic);
    if (!parsed) {
      this.log.warn(`unknown topic: ${topic}`);
      return;
    }

    // Every non-CoJP uplink is a protobuf UplinkEnvelope; CoJP bytes are
    // opaque OSCORE and go to the JRC after the identity check.
    const isCojp = parsed.kind === 'dev' && parsed.leaf === 'cojp';
    let decoded: DecodedUplink | null = null;
    if (!isCojp) {
      if (!isProtobufContentType(contentType)) {
        this.log.warn(`drop ${topic}: content-type '${contentType ?? '(none)'}' — protobuf only`);
        return;
      }
      try {
        decoded = decodeProtobufUplink(parsed, new Uint8Array(payload));
      } catch (err) {
        this.log.warn(`invalid protobuf ${topic}: ${(err as Error).message}`);
        return;
      }
    }

    const gatewayId = await this.checkGateway(parsed, topic, certFingerprint);
    if (!gatewayId) return;

    if (isCojp) {
      await this.handleCojp(parsed, payload);
      return;
    }
    // A queued management command (UNPROVISION after a release) goes out
    // through whichever gateway the node is heard on.
    if (parsed.kind === 'dev' && parsed.eui64Hex) {
      this.jrcMgmt.onLeafSeen(parsed.gatewayCode, parsed.eui64Hex);
    }
    if (!decoded) return;

    if (decoded.kind === 'gw/status') {
      const v = GatewayStatusUplink.safeParse(decodedToRaw(decoded));
      if (!v.success) {
        this.log.warn(`invalid gw/status payload: ${v.error.message}`);
        return;
      }
      // lastSeenAt is cloud time (presence); gateways without NTP report
      // uptime in `ts`, kept as reportedAt for skew checks.
      await this.gateways
        .applyStatus({
          id: gatewayId,
          firmware: v.data.firmware,
          uptimeSec: v.data.uptimeSec,
          nodeCount: v.data.nodeCount,
          meshDepth: v.data.meshDepth,
          region: v.data.region,
          hwModel: v.data.hwModel,
          lastSeenAt: new Date(),
          reportedAt: v.data.ts,
        })
        .catch((err) => this.log.warn(`gateway status failed: ${(err as Error).message}`));
      this.log.debug(`gateway ${parsed.gatewayCode} · ${v.data.nodeCount} nodes`);
      return;
    }

    if (decoded.kind === 'gw/event') {
      const v = GatewayEventUplink.safeParse(decodedToRaw(decoded));
      if (!v.success) {
        this.log.warn(`invalid gw/event payload: ${v.error.message}`);
        return;
      }
      await this.gatewayAudit.record({
        gatewayId,
        event: v.data.type,
        detail: { ts: v.data.ts.toISOString(), ...(v.data.payload ?? {}) },
      });
      return;
    }

    if (decoded.kind === 'dev/status' && parsed.eui64Hex) {
      await this.handleDeviceStatus(parsed.eui64Hex, gatewayId, decoded);
    }
  }

  /**
   * Who may mutate state. Two paths:
   *  - the broker forwards a cert fingerprint (EMQX): look up that exact
   *    gateway and check CN against the topic;
   *  - Mosquitto: on the mTLS listener `use_identity_as_username` + the
   *    `tb/%u/#` ACL already pin the cert CN to the topic, so the topic
   *    is trusted and only the row's status is checked.
   * Without MQTT_REQUIRE_MTLS any known gateway code passes (dev).
   * Returns the gateway id, or null when the frame is dropped.
   */
  private async checkGateway(
    parsed: ParsedTopic,
    topic: string,
    certFingerprint: string | null,
  ): Promise<string | null> {
    if (env.MQTT_REQUIRE_MTLS && certFingerprint) {
      const gateway = await this.gateways.byFingerprint(certFingerprint);
      if (gateway?.status !== 'active') {
        await this.gatewayAudit.record({
          event: 'spoof_attempt',
          certFp: certFingerprint,
          detail: { reason: 'unknown-or-inactive-gateway', topic },
        });
        this.log.warn(`drop ${topic}: fingerprint not active`);
        return null;
      }
      if (gateway.serial !== parsed.gatewayCode) {
        await this.gatewayAudit.record({
          gatewayId: gateway.id,
          event: 'spoof_attempt',
          certFp: certFingerprint,
          detail: {
            reason: 'cn-topic-mismatch',
            expected: gateway.serial,
            got: parsed.gatewayCode,
          },
        });
        this.log.warn(
          `drop ${topic}: cert serial ${gateway.serial} != topic ${parsed.gatewayCode}`,
        );
        return null;
      }
      return gateway.id;
    }

    if (env.MQTT_REQUIRE_MTLS) {
      const [row] = await this.db
        .select({ id: gateways.id, status: gateways.status })
        .from(gateways)
        .where(eq(gateways.code, parsed.gatewayCode))
        .limit(1);
      if (row?.status !== 'active') {
        await this.gatewayAudit.record({
          gatewayId: row?.id ?? null,
          event: 'spoof_attempt',
          detail: { reason: 'unknown-or-inactive-gateway', topic },
        });
        this.log.warn(`drop ${topic}: gateway ${parsed.gatewayCode} not active`);
        return null;
      }
      return row.id;
    }

    const id = await this.resolveGatewayId(parsed.gatewayCode);
    if (!id) this.log.warn(`drop ${topic}: unknown gateway code ${parsed.gatewayCode}`);
    return id;
  }

  private async handleDeviceStatus(
    eui64Hex: string,
    gatewayId: string,
    decoded: Extract<DecodedUplink, { kind: 'dev/status' }>,
  ): Promise<void> {
    const v = DeviceStatusUplink.safeParse(decodedToRaw(decoded));
    if (!v.success) {
      this.log.warn(`invalid dev/status payload: ${v.error.message}`);
      return;
    }
    const device = await this.deviceByEuiHex(eui64Hex);
    if (!device) return;

    const [updated] = await this.db
      .update(devices)
      .set({
        battery: v.data.battery,
        signal: v.data.signal,
        firmware: v.data.firmware,
        // lastSeenAt = cloud time (presence); reportedAt = the node's `ts`.
        lastSeenAt: new Date(),
        reportedAt: v.data.ts,
        txPowerToParentDbm: v.data.txPowerToParentDbm,
        parentPathLossDb: v.data.parentPathLossDb,
        ackBroadcastTxPowerDbm: v.data.ackBroadcastTxPowerDbm,
        updatedAt: new Date(),
      })
      .where(eq(devices.id, device.id))
      .returning();
    if (updated) this.realtime.publishDeviceUpdate(updated as unknown as Device);

    const mesh = meshFromContext(decoded.data.gatewayContext);
    await this.db
      .insert(deviceTelemetry)
      .values({
        deviceId: device.id,
        gatewayId,
        battery: v.data.battery,
        signal: v.data.signal,
        firmware: v.data.firmware,
        meshDepth: v.data.meshDepth ?? null,
        txPowerToParentDbm: v.data.txPowerToParentDbm,
        parentPathLossDb: v.data.parentPathLossDb,
        ackBroadcastTxPowerDbm: v.data.ackBroadcastTxPowerDbm,
        ...mesh,
        ts: v.data.ts,
      })
      .catch((err) => this.log.warn(`telemetry insert failed: ${(err as Error).message}`));
  }

  /**
   * CoJP: a CON 0.02 is a Join_Request for the JRC; a piggybacked ACK with
   * a 2.xx / 4.xx / 5.xx code answers a management request (cojp-mgmt.md).
   */
  private async handleCojp(parsed: ParsedTopic, payload: Buffer): Promise<void> {
    if (!parsed.eui64Hex) return;
    const bytes = new Uint8Array(payload);
    const head = peekCoapHeader(bytes);
    if (head && head.type === COAP_ACK && [2, 4, 5].includes(head.code >> 5)) {
      const matched = await this.jrcMgmt.handleResponse(parsed.gatewayCode, parsed.eui64Hex, bytes);
      if (!matched) this.log.debug(`cojp: unmatched management response from ${parsed.eui64Hex}`);
      return;
    }
    const eui64 = new Uint8Array(Buffer.from(parsed.eui64Hex, 'hex'));
    const result = await this.jrc.handleJoinRequest({
      gatewayCode: parsed.gatewayCode,
      eui64,
      oscoreBytes: bytes,
    });
    if (!result) return; // dropped (replay / unknown node / bad shape)
    this.jrcPublisher.publish(parsed.gatewayCode, eui64, result.oscoreResponse);
  }

  // Not cached: a released gateway must stop resolving at once.
  private async resolveGatewayId(gatewayCode: string): Promise<string | null> {
    const [row] = await this.db
      .select({ id: gateways.id })
      .from(gateways)
      .where(eq(gateways.code, gatewayCode))
      .limit(1);
    return row?.id ?? null;
  }

  /** The live `devices` row behind an identity EUI, via the registry; null = shed. */
  private async deviceByEuiHex(eui64Hex: string): Promise<DeviceCacheEntry | null> {
    const cached = this.deviceByEui.get(eui64Hex);
    if (cached) return cached;
    const [row] = await this.db
      .select({ id: devices.id, code: devices.code })
      .from(nodeRegistry)
      .innerJoin(devices, and(eq(devices.code, nodeRegistry.serial), isNull(devices.releasedAt)))
      .where(eq(nodeRegistry.eui64, Buffer.from(eui64Hex, 'hex')))
      .limit(1);
    if (!row) {
      this.log.warn(`drop dev frame: eui64 ${eui64Hex} has no joined device`);
      return null;
    }
    this.deviceByEui.set(eui64Hex, row);
    return row;
  }

  /** Drop a node from the EUI cache, e.g. after its release. */
  forgetDevice(eui64Hex: string): void {
    this.deviceByEui.delete(eui64Hex);
  }
}

/**
 * Flatten a decoded uplink to the JSON shape the Zod validators take
 * (dates as ISO strings, link context threaded separately). Exported for
 * the spec.
 */
export function decodedToRaw(decoded: DecodedUplink): Record<string, unknown> {
  const { ts } = decoded.data;
  if (decoded.kind === 'gw/status') {
    const d = decoded.data;
    return {
      ts: ts.toISOString(),
      gatewayCode: d.gatewayCode,
      firmware: d.firmware,
      uptimeSec: d.uptimeSec,
      nodeCount: d.nodeCount,
      meshDepth: d.meshDepth,
      hwModel: d.hwModel,
      ...(d.region != null ? { region: d.region } : {}),
    };
  }
  if (decoded.kind === 'gw/event') {
    return { ts: ts.toISOString(), type: decoded.data.type, payload: decoded.data.payload };
  }
  const d = decoded.data;
  return {
    ts: ts.toISOString(),
    ...(d.deviceCode ? { deviceCode: d.deviceCode } : {}),
    battery: d.battery,
    signal: d.signal,
    firmware: d.firmware,
    ...(d.meshDepth != null ? { meshDepth: d.meshDepth } : {}),
    txPowerToParentDbm: d.txPowerToParentDbm,
    parentPathLossDb: d.parentPathLossDb,
    ackBroadcastTxPowerDbm: d.ackBroadcastTxPowerDbm,
  };
}

// Gateway-added link quality as typed telemetry columns; NULL when omitted.
function meshFromContext(ctx: GatewayLinkContext): {
  rssiDbm: number | null;
  lqi: number | null;
  hopCount: number | null;
  parentEui64: string | null;
} {
  return {
    rssiDbm: ctx.meshRssiDbm ?? null,
    lqi: ctx.meshLqi ?? null,
    hopCount: ctx.hopCount ?? null,
    parentEui64: ctx.upstreamNeighborEui64
      ? Array.from(ctx.upstreamNeighborEui64, (b) => b.toString(16).padStart(2, '0')).join(':')
      : null,
  };
}

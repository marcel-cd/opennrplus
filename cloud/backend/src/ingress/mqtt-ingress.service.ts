// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  Inject,
  Injectable,
  Logger,
  type OnModuleDestroy,
  type OnModuleInit,
} from '@nestjs/common';
import {
  DeviceStatusUplink,
  GatewayEventUplink,
  GatewayStatusUplink,
  JoinLogUplink,
  JoinNodeUplink,
  NodeInfoUplink,
  NodeUpdateUplink,
  type ParsedTopic,
  parseAppDown,
  parseTopic,
} from '@opennrplus/shared';
import {
  type DecodedUplink,
  decodeProtobufUplink,
  isProtobufContentType,
} from '@opennrplus/shared/mqtt/encoding';
import mqtt, { type MqttClient } from 'mqtt';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { DiagnosticsService } from '../diagnostics/diagnostics.service.js';
import { NodeUpdateService } from '../firmware/node-update.service.js';
import { AirtimeService } from '../gateways/airtime.service.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { SettingsService } from '../gateways/settings.service.js';
import { JoinReportService } from '../nodes/join-report.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { AppMessagesService } from './app-messages.service.js';
import { GatewayCheckService } from './gateway-check.service.js';
import { NodeDataService } from './node-data.service.js';
import { NodeLookup } from './node-lookup.js';
import { decodedToRaw } from './uplink-raw.js';

/**
 * Subscribes to the gateways' uplinks (`_001` wire, `@opennrplus/shared/mqtt`):
 *   tb/{gw}/gw/status             gateway heartbeat
 *   tb/{gw}/gw/event              gateway lifecycle frame
 *   tb/{gw}/gw/join               the gateway's join server: a node in its
 *                                 registry, a join log entry (plan 3.4b)
 *   tb/{gw}/dev/{eui64}/status    node status report
 *   tb/{gw}/dev/{eui64}/app       a node app's own message, and
 *   app/{eui64}/down              its backend's (AppMessagesService)
 *
 * The `{eui64}` segment is the node's identity EUI (or the gateway's
 * pseudo EUI-64 of a node it knows only by Long RD ID, host-link.md); a
 * frame whose EUI has no joined device is shed (no auto-provisioning) and
 * noted once per node and minute (DropLog). Node events
 * (`dev/+/event`) carry the demo node's events (OnrpNodeEvent, plan 5.4);
 * sensor reports come on `dev/+/status` (NodeDataService).
 */
@Injectable()
export class MqttIngressService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('MqttIngress');
  private client: MqttClient | null = null;
  private readonly nodes: NodeLookup;

  constructor(
    @Inject(DB) readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(AirtimeService) private readonly airtime: AirtimeService,
    @Inject(SettingsService) private readonly settings: SettingsService,
    @Inject(DiagnosticsService) private readonly diagnostics: DiagnosticsService,
    @Inject(GatewayAuditService) private readonly gatewayAudit: GatewayAuditService,
    @Inject(GatewayCheckService) private readonly gatewayCheck: GatewayCheckService,
    @Inject(JoinReportService) private readonly joinReport: JoinReportService,
    @Inject(NodeDataService) private readonly nodeData: NodeDataService,
    @Inject(NodeUpdateService) private readonly nodeUpdate: NodeUpdateService,
    @Inject(AppMessagesService) private readonly apps: AppMessagesService,
  ) {
    this.nodes = new NodeLookup(db, diagnostics, this.log);
  }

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
        [
          'tb/+/gw/status',
          'tb/+/gw/event',
          'tb/+/gw/join',
          'tb/+/gw/diag',
          'tb/+/gw/settings',
          'tb/+/dev/+/status',
          'tb/+/dev/+/event',
          'tb/+/dev/+/update',
          'tb/+/dev/+/app',
        ],
        (err) => {
          if (err) this.log.error(`subscribe failed: ${err.message}`);
        },
      );
      // QoS 1: the broker hands a message on with the lower of the
      // publisher's and the subscription's QoS, and the backend's QoS is
      // the mesh's (doc/cloud/app-messages.org).
      this.client?.subscribe('app/+/down', { qos: 1 }, (err) => {
        if (err) this.log.error(`subscribe failed: ${err.message}`);
      });
    });
    this.client.on('reconnect', () => this.log.debug('reconnecting…'));
    this.client.on('error', (err) => this.log.error(`mqtt error: ${err.message}`));
    this.client.on('message', (topic, payload, packet) => {
      const appNode = parseAppDown(topic);
      if (appNode) {
        this.apps.down(appNode, payload, packet.qos).catch((err) => {
          this.log.error(`handle ${topic} failed: ${(err as Error).message}`);
        });
        return;
      }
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

    // Nothing in it: a retained topic being cleared (a gateway was removed).
    if (payload.length === 0) return;

    // Every uplink is a protobuf UplinkEnvelope.
    if (!isProtobufContentType(contentType)) {
      this.log.warn(`drop ${topic}: content-type '${contentType ?? '(none)'}' — protobuf only`);
      return;
    }
    let decoded: DecodedUplink | null = null;
    try {
      decoded = decodeProtobufUplink(parsed, new Uint8Array(payload));
    } catch (err) {
      this.log.warn(`invalid protobuf ${topic}: ${(err as Error).message}`);
      return;
    }

    const gatewayId = await this.gatewayCheck.check(parsed, topic, certFingerprint);
    if (!gatewayId || !decoded) return;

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
          joiningLeftSec: v.data.joiningLeftSec,
          joiningHow: v.data.joiningHow ?? null,
          lastSeenAt: new Date(),
          reportedAt: v.data.ts,
        })
        .catch((err) => this.log.warn(`gateway status failed: ${(err as Error).message}`));
      if (v.data.airtime) {
        await this.airtime
          .apply(gatewayId, v.data.airtime)
          .then(() => this.realtime.publishCacheInvalidate(['network']))
          .catch((err) => this.log.warn(`airtime profiles failed: ${(err as Error).message}`));
      }
      this.diagnostics.seenGateway(gatewayId, parsed.gatewayCode);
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

    if (decoded.kind === 'gw/settings') {
      // What it was built with (plan 4.10b), retained: the keys to show and check.
      const { ts: _ts, ...report } = decoded.data;
      await this.settings.apply(gatewayId, report);
      await this.diagnostics.settingsChanged();
      this.realtime.publishCacheInvalidate(['network']);
      return;
    }

    if (decoded.kind === 'gw/diag' || decoded.kind === 'dev/diag') {
      await this.nodes.diag(parsed, topic, payload.length, gatewayId, decoded);
      return;
    }

    if (decoded.kind === 'gw/join-node') {
      const v = JoinNodeUplink.safeParse(decodedToRaw(decoded));
      if (!v.success) {
        this.log.warn(`invalid gw/join node: ${v.error.message}`);
        return;
      }
      const out = await this.joinReport.onNode(gatewayId, parsed.gatewayCode, v.data);
      if (out.changed) this.nodes.forget(v.data.eui64Hex);
      return;
    }

    if (decoded.kind === 'gw/join-log') {
      const v = JoinLogUplink.safeParse(decodedToRaw(decoded));
      if (!v.success) {
        this.log.warn(`invalid gw/join log entry: ${v.error.message}`);
        return;
      }
      await this.joinReport.onLog(gatewayId, v.data);
      return;
    }

    if (decoded.kind === 'dev/status' && parsed.eui64Hex) {
      await this.handleDeviceStatus(parsed, topic, payload.length, gatewayId, decoded);
      return;
    }
    if (decoded.kind === 'dev/app' && parsed.eui64Hex) {
      const device = await this.nodes.joined(parsed, topic, payload.length);
      if (device) await this.apps.up(device.id, gatewayId, parsed.eui64Hex, decoded.data.message);
      return;
    }
    if (decoded.kind === 'dev/info' && parsed.eui64Hex) {
      const v = NodeInfoUplink.safeParse(decodedToRaw(decoded));
      if (!v.success) {
        this.log.warn(`invalid node info: ${v.error.message}`);
        return;
      }
      const device = await this.nodes.joined(parsed, topic, payload.length);
      if (device) await this.nodeData.onInfo(device.id, gatewayId, v.data);
      return;
    }
    if (decoded.kind === 'dev/update' && parsed.eui64Hex) {
      const v = NodeUpdateUplink.safeParse(decodedToRaw(decoded));
      const device = v.success ? await this.nodes.joined(parsed, topic, payload.length) : null;
      if (device && v.success) await this.nodeUpdate.onReport(device.id, v.data);
      return;
    }
    if ((decoded.kind === 'dev/sensor' || decoded.kind === 'dev/node-event') && parsed.eui64Hex) {
      const device = await this.nodes.joined(parsed, topic, payload.length);
      if (!device) return;
      if (decoded.kind === 'dev/sensor') {
        await this.nodeData.onSensor(device.id, gatewayId, decoded.data);
      } else {
        await this.nodeData.onEvent(
          device.id,
          { id: gatewayId, code: parsed.gatewayCode },
          parsed.eui64Hex,
          decoded.data,
        );
      }
    }
  }

  private async handleDeviceStatus(
    parsed: ParsedTopic,
    topic: string,
    bytes: number,
    gatewayId: string,
    decoded: Extract<DecodedUplink, { kind: 'dev/status' }>,
  ): Promise<void> {
    const v = DeviceStatusUplink.safeParse(decodedToRaw(decoded));
    if (!v.success) {
      this.log.warn(`invalid dev/status payload: ${v.error.message}`);
      return;
    }
    const device = await this.nodes.joined(parsed, topic, bytes);
    if (!device) return;
    await this.nodeData.onStatus(device.id, gatewayId, v.data, decoded.data.gatewayContext);
  }

  /** Drop a node from the EUI cache, e.g. after its release. */
  forgetDevice(eui64Hex: string): void {
    this.nodes.forget(eui64Hex);
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  Inject,
  Injectable,
  Logger,
  type OnModuleDestroy,
  type OnModuleInit,
} from '@nestjs/common';
import {
  GatewayStatusUplink,
  JoinLogUplink,
  JoinNodeUplink,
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
import { GatewayUpdateService } from '../gateway-update/gateway-update.service.js';
import { AirtimeService } from '../gateways/airtime.service.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { SettingsService } from '../gateways/settings.service.js';
import { NetworkStateService } from '../network/network-state.service.js';
import { JoinReportService } from '../nodes/join-report.service.js';
import { PeerRelayService } from '../peer/peer-relay.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { AppMessagesService } from './app-messages.service.js';
import { CommandResultService } from './command-result.service.js';
import { DeviceUplinks } from './device-uplinks.js';
import { GatewayCheckService } from './gateway-check.service.js';
import { GatewayEvents } from './gateway-events.js';
import { NodeDataService } from './node-data.service.js';
import { NodeLookup } from './node-lookup.js';
import { packetProps } from './packet-props.js';
import { decodedToRaw } from './uplink-raw.js';

/**
 * Subscribes to the gateways' uplinks (`_001` wire, `@opennrplus/shared/mqtt`):
 *   tb/{gw}/gw/status             gateway heartbeat
 *   tb/{gw}/gw/event              gateway lifecycle frame, its own
 *                                 update's progress (GatewayEvents)
 *   tb/{gw}/gw/join               the gateway's join server: a node in its
 *                                 registry, a join log entry
 *   tb/{gw}/network/state         the network the gateway runs, retained
 *                                 (NetworkStateService; J3)
 *   tb/{gw}/gw/peer               a node's message to a node under another
 *                                 gateway, the word on one (PeerRelayService)
 *   tb/{gw}/dev/{eui64}/status    node status report
 *   tb/{gw}/dev/{eui64}/app       a node app's own message, and
 *   app/{eui64}/down              its backend's (AppMessagesService)
 *   tb/{gw}/dev/{eui64}/sent      what became of a confirmed message to
 *                                 the node (CommandResultService)
 *
 * The `{eui64}` segment is the node's identity EUI (or the gateway's
 * pseudo EUI-64 of a node it knows only by Long RD ID, host-link.md); a
 * frame whose EUI has no joined device is shed (no auto-provisioning) and
 * noted once per node and minute (DropLog). Node events
 * (`dev/+/event`) carry the demo node's events (OnrpNodeEvent);
 * sensor reports come on `dev/+/status` (NodeDataService). The nodes'
 * uplinks are handed on by DeviceUplinks.
 */
@Injectable()
export class MqttIngressService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('MqttIngress');
  private client: MqttClient | null = null;
  private readonly nodes: NodeLookup;
  private readonly devices: DeviceUplinks;
  private readonly gatewayEvents: GatewayEvents;

  constructor(
    @Inject(DB) readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(AirtimeService) private readonly airtime: AirtimeService,
    @Inject(SettingsService) private readonly settings: SettingsService,
    @Inject(DiagnosticsService) private readonly diagnostics: DiagnosticsService,
    @Inject(GatewayAuditService) gatewayAudit: GatewayAuditService,
    @Inject(GatewayUpdateService) gatewayUpdate: GatewayUpdateService,
    @Inject(GatewayCheckService) private readonly gatewayCheck: GatewayCheckService,
    @Inject(JoinReportService) private readonly joinReport: JoinReportService,
    @Inject(NodeDataService) nodeData: NodeDataService,
    @Inject(NodeUpdateService) nodeUpdate: NodeUpdateService,
    @Inject(AppMessagesService) private readonly apps: AppMessagesService,
    @Inject(CommandResultService) results: CommandResultService,
    @Inject(NetworkStateService) private readonly networkState: NetworkStateService,
    @Inject(PeerRelayService) private readonly peers: PeerRelayService,
  ) {
    this.nodes = new NodeLookup(db, diagnostics, this.log);
    this.devices = new DeviceUplinks(this.nodes, nodeData, nodeUpdate, apps, results, this.log);
    this.gatewayEvents = new GatewayEvents(gatewayAudit, gatewayUpdate, this.log);
  }

  async onModuleInit(): Promise<void> {
    this.client = mqtt.connect(env.MQTT_URL, {
      // One name and a session the broker keeps (Clean Start off, Session
      // Expiry), the subscriptions below at QoS 1: what a gateway publishes
      // while the backend restarts waits at the broker and comes when it is
      // back. (Before: a new name at every start and QoS 0 — a node's
      // message in that moment was lost, though its gateway had confirmed
      // it to the node.)
      clientId: `${env.MQTT_CLIENT_ID}-in`,
      clean: false,
      properties: { sessionExpiryInterval: env.MQTT_SESSION_KEEP_S },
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
          'tb/+/gw/peer',
          'tb/+/network/state',
          'tb/+/dev/+/status',
          'tb/+/dev/+/event',
          'tb/+/dev/+/update',
          'tb/+/dev/+/app',
          'tb/+/dev/+/sent',
        ],
        { qos: 1 },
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
      const props = packetProps(packet);
      const appNode = parseAppDown(topic);
      if (appNode) {
        // The sender's correlation data goes back with what became of the
        // message (app/<eui64>/sent).
        this.apps.down(appNode, payload, packet.qos, props.correlationData).catch((err) => {
          this.log.error(`handle ${topic} failed: ${(err as Error).message}`);
        });
        return;
      }
      this.handleMessage(topic, payload, props.certFingerprint, props.contentType).catch((err) => {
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
    // Whatever came through it proves the gateway is there (its status below
    // stamps it itself).
    if (decoded.kind !== 'gw/status') {
      await this.gateways
        .heard(gatewayId)
        .catch((err) => this.log.warn(`gateway heard failed: ${(err as Error).message}`));
    }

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
          radioFirmware: v.data.radioFirmware,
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
      await this.gatewayEvents.handle(gatewayId, decoded);
      return;
    }

    if (decoded.kind === 'gw/settings') {
      // What it was built with, retained: the keys to show and check.
      const { ts: _ts, ...report } = decoded.data;
      await this.settings.apply(gatewayId, report);
      await this.diagnostics.settingsChanged();
      this.realtime.publishCacheInvalidate(['network']);
      return;
    }

    if (decoded.kind === 'gw/peer-message' || decoded.kind === 'gw/peer-word') {
      await this.peers.handle(parsed.gatewayCode, decoded);
      return;
    }

    if (decoded.kind === 'network/state') {
      await this.networkState.onState(gatewayId, parsed.gatewayCode, decoded.data);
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

    await this.devices.handle({ parsed, topic, bytes: payload.length, gatewayId }, decoded);
  }

  /** Drop a node from the EUI cache, e.g. after its release. */
  forgetDevice(eui64Hex: string): void {
    this.nodes.forget(eui64Hex);
  }
}

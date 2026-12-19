// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Injectable, Logger, type OnModuleDestroy, type OnModuleInit } from '@nestjs/common';
import { appTopics, type DevicesRosterPayload, topics } from '@opennrplus/shared';
import { type GatewayLinkContext, PROTOBUF_CONTENT_TYPE } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import mqtt, { type IClientPublishOptions, type MqttClient } from 'mqtt';
import { env } from '../config/env.js';
import { CommandRefs } from './command-refs.js';
import {
  dateToTimestamp,
  hexToBytes,
  type NodeRecordDownlink,
  nodeRecordToProto,
  rosterToProto,
} from './downlink-shapes.js';

export type { NodeRecordDownlink } from './downlink-shapes.js';

/**
 * Downlink publisher, on its own MQTT client so a backpressured uplink
 * subscriber can't delay downlinks. Every payload is a
 * `onrp.cloud.DownlinkEnvelope` (`_001` wire).
 */
@Injectable()
export class MqttPublisherService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('MqttPublisher');
  private client: MqttClient | null = null;
  /** The references of the confirmed messages to nodes, for their results. */
  readonly refs = new CommandRefs();

  async onModuleInit(): Promise<void> {
    this.client = mqtt.connect(env.MQTT_URL, {
      clientId: `${env.MQTT_CLIENT_ID}-pub-${Math.random().toString(36).slice(2, 8)}`,
      username: env.MQTT_USERNAME,
      password: env.MQTT_PASSWORD,
      reconnectPeriod: 5_000,
      // v5: every publish carries a content-type, so the gateway dispatches
      // without sniffing the payload.
      protocolVersion: 5,
    });
    this.client.on('connect', () => this.log.log(`publisher connected to ${env.MQTT_URL}`));
    this.client.on('error', (err) => this.log.error(`mqtt publisher error: ${err.message}`));
  }

  async onModuleDestroy(): Promise<void> {
    await new Promise<void>((resolve) => {
      if (!this.client) return resolve();
      this.client.end(false, {}, () => resolve());
    });
  }

  /**
   * The node registry for the gateways: the joined nodes (EUI-64, serial, Long RD ID), the Known,
   * approved and blocked ones. Retained: the broker replays the latest to a
   * (re-)subscribing gateway, so a reboot needs no "send me the roster".
   */
  async publishDevicesRoster(gatewayCode: string, payload: DevicesRosterPayload): Promise<void> {
    this.publishProto(
      topics.devicesRoster(gatewayCode),
      { devicesRoster: rosterToProto(payload) },
      { retain: true },
    );
  }

  /**
   * The network a gateway runs. Retained: the gateway gets the
   * latest at every (re-)subscription.
   */
  publishNetworkConfig(gatewayCode: string, config: onrp.cloud.INetworkConfig): void {
    this.publishProto(topics.network(gatewayCode), { networkConfig: config }, { retain: true });
  }

  /**
   * A gateway's own NetworkState goes from the broker (an empty retained
   * message, MQTT 5.0, 3.3.1.3): a new board of it must not be taken for
   * having its network before it says so itself.
   */
  clearNetworkState(gatewayCode: string): void {
    this.publishRaw(topics.networkState(gatewayCode), Buffer.alloc(0), { qos: 1, retain: true });
  }

  /**
   * A gateway is gone: the broker forgets what is retained under its code —
   * its NetworkConfig (the network's keys) and the roster from the cloud,
   * its settings report and its NetworkState (the keys again) from the
   * gateway itself — on an empty retained message (MQTT 5.0, 3.3.1.3).
   */
  clearRetained(gatewayCode: string): void {
    for (const topic of [
      topics.network(gatewayCode),
      topics.networkState(gatewayCode),
      topics.devicesRoster(gatewayCode),
      topics.gatewaySettings(gatewayCode),
      topics.updateControl(gatewayCode),
    ]) {
      if (!this.client) {
        this.log.error(`clearing ${topic} dropped: client not connected`);
        continue;
      }
      this.client.publish(topic, Buffer.alloc(0), { qos: 1, retain: true }, (err) => {
        if (err) this.log.error(`clearing ${topic} failed: ${err.message}`);
      });
    }
  }

  /**
   * Joining opened (`openS` seconds, 0xFFFFFFFF until closed) or closed (0) by the operator
   *. Not retained: a gateway that reconnects must not open again.
   */
  publishJoinCommand(gatewayCode: string, openS: number): void {
    this.publishProto(topics.joinCommand(gatewayCode), { joinCommand: { openS } });
  }

  /**
   * The answer to a gateway that serves a node without the record of its join
   * (JoinNode CHANGE_NEED), beside the joining command on `tb/<gw>/join/cmd`.
   * Not retained: the record is a secret and must not stay at the broker; a gateway
   * that missed it asks again.
   */
  publishNodeRecord(gatewayCode: string, r: NodeRecordDownlink): void {
    this.publishProto(topics.joinCommand(gatewayCode), {
      joinCommand: { record: nodeRecordToProto(r) },
    });
  }

  /**
   * Diagnostics on for `seconds` (0: off), a round every `intervalS`.
   * Not retained: a gateway that reconnects is told again by the cloud.
   */
  publishDiagCommand(gatewayCode: string, seconds: number, intervalS: number): void {
    this.publishProto(topics.diagCommand(gatewayCode), {
      diagCommand: { seconds, intervalS },
    });
  }

  /**
   * A command to one node: its mesh Envelope in a DeviceCommandFrame on
   * `tb/<gw>/dev/<eui64>/cmd`, which the gateway sends down. Not retained.
   * qos (rule Q1): 1, the gateway's radio repeats it until the node
   * confirmed it — it goes with a reference, and the gateway says what
   * became of it (CommandResultService); 0, best effort.
   */
  publishDeviceCommand(
    gatewayCode: string,
    eui64Hex: string,
    meshEnvelope: Uint8Array,
    qos: 0 | 1 = 0,
  ): void {
    const ref = qos === 1 ? this.refs.issue({ eui64Hex, gatewayCode, app: false }) : 0;
    this.publishProto(topics.deviceCommand(gatewayCode, eui64Hex), {
      deviceCommand: { targetEui64: hexToBytes(eui64Hex), meshEnvelope, qos, ref },
    });
  }

  /**
   * A node app's own message for the node (doc/cloud/app-messages.org): its
   * octets in the DeviceCommandFrame's app_message, which the gateway sends
   * as they are on the app's endpoint. Not retained. With QoS 1 it goes
   * with a reference, kept with the correlation data its sender gave it:
   * what became of it is told on `app/<eui64>/sent` (publishAppSent).
   */
  publishAppCommand(
    gatewayCode: string,
    eui64Hex: string,
    message: Uint8Array,
    qos: 0 | 1,
    correlationData?: Buffer,
  ): void {
    const ref =
      qos === 1
        ? this.refs.issue({
            eui64Hex,
            gatewayCode,
            app: true,
            ...(correlationData?.length ? { correlationData } : {}),
          })
        : 0;
    this.publishProto(topics.deviceCommand(gatewayCode, eui64Hex), {
      deviceCommand: { targetEui64: hexToBytes(eui64Hex), appMessage: message, qos, ref },
    });
  }

  /**
   * A node app's own message to the app's backend, on `app/<eui64>/up`: its
   * octets as the node's app sent them, nothing around them. Not retained.
   * What its gateway told of its way goes beside them as MQTT 5 user
   * properties, each only when known: `hops` (1: straight to the gateway)
   * and `delay_ms` (how long it was on its way to the gateway's radio).
   */
  publishAppUp(eui64Hex: string, message: Uint8Array, link: GatewayLinkContext = {}): void {
    const userProperties: Record<string, string> = {};
    if (link.hopCount != null) userProperties.hops = String(link.hopCount);
    if (link.meshDelayMs != null) userProperties.delay_ms = String(link.meshDelayMs);
    const known = Object.keys(userProperties).length > 0;
    this.publishRaw(appTopics.up(eui64Hex), Buffer.from(message), {
      qos: 1,
      ...(known ? { properties: { userProperties } } : {}),
    });
  }

  /**
   * What became of a confirmed message to a node, to the app's backend on
   * `app/<eui64>/sent`: the text `delivered` or `not delivered`, with the
   * correlation data the backend gave its message. Not retained.
   */
  publishAppSent(eui64Hex: string, delivered: boolean, correlationData?: Buffer): void {
    this.publishRaw(appTopics.sent(eui64Hex), delivered ? 'delivered' : 'not delivered', {
      qos: 1,
      ...(correlationData ? { properties: { correlationData } } : {}),
    });
  }

  /**
   * A node's message from under another gateway, or the word on one a node
   * there sent, to the gateway that serves the other end, on
   * `tb/<gw>/peer/cmd` (rule D2, doc/cloud/peer.org). Not retained: what a
   * gateway missed while away the cloud holds for it (PeerRelay).
   */
  publishPeer(
    gatewayCode: string,
    out: Pick<onrp.cloud.IDownlinkEnvelope, 'peerMessage' | 'peerWord'>,
  ): void {
    this.publishProto(topics.peerCommand(gatewayCode), out);
  }

  /**
   * A node update file to a gateway: the file as it is (TS 103
   * 874-4 4.2 — its header says its length and image ID), not retained; the
   * gateway writes it to flash piece by piece.
   */
  publishUpdateFile(gatewayCode: string, file: Buffer): void {
    this.publishRaw(topics.updateFile(gatewayCode), file, {
      qos: 1,
      properties: { contentType: 'application/octet-stream' },
    });
  }

  /** Whether the broker session is up: a publish now goes out, not into a queue. */
  get connected(): boolean {
    return this.client?.connected ?? false;
  }

  /**
   * The gateway's own update (rule U1, doc/gateway/update.org): its image
   * as it is on `tb/<gw>/gw/image`, the whole file in one message (the
   * broker takes up to 2 MB, infra/mosquitto.conf). QoS 1, not retained:
   * a gateway that connects later must not get it again. Resolves when
   * the broker took it (PUBACK), rejects with the client's reason.
   */
  publishGatewayImage(gatewayCode: string, image: Buffer): Promise<void> {
    const client = this.client;
    if (!client) return Promise.reject(new Error('client not connected'));
    return new Promise((resolve, reject) => {
      client.publish(
        topics.gatewayImage(gatewayCode),
        image,
        { qos: 1, retain: false, properties: { contentType: 'application/octet-stream' } },
        (err) => (err ? reject(err) : resolve()),
      );
    });
  }

  /** The update's control (OTA Control Element) for a gateway's CDD, retained. */
  publishUpdateControl(gatewayCode: string, control: onrp.cloud.IUpdateControl): void {
    this.publishProto(
      topics.updateControl(gatewayCode),
      { updateControl: control },
      { retain: true },
    );
  }

  /** Encode and publish a `DownlinkEnvelope`; stamps `ts` and the content-type. */
  private publishProto(
    topic: string,
    payload: onrp.cloud.IDownlinkEnvelope,
    opts?: { retain?: boolean },
  ): void {
    const bytes = onrp.cloud.DownlinkEnvelope.encode({
      ts: dateToTimestamp(new Date()),
      ...payload,
    }).finish();
    this.publishRaw(topic, Buffer.from(bytes), {
      qos: 1,
      retain: opts?.retain ?? false,
      properties: { contentType: PROTOBUF_CONTENT_TYPE },
    });
  }

  /** Publish as it is; a failure is logged, nothing is repeated. */
  private publishRaw(topic: string, payload: Buffer | string, opts: IClientPublishOptions): void {
    if (!this.client) {
      this.log.error(`publish ${topic} dropped: client not connected`);
      return;
    }
    this.client.publish(topic, payload, opts, (err) => {
      if (err) this.log.error(`publish ${topic} failed: ${err.message}`);
    });
  }
}

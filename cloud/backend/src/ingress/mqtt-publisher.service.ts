// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Injectable, Logger, type OnModuleDestroy, type OnModuleInit } from '@nestjs/common';
import {
  appTopics,
  type DeviceRosterState,
  type DevicesRosterPayload,
  topics,
} from '@opennrplus/shared';
import { PROTOBUF_CONTENT_TYPE } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import mqtt, { type MqttClient } from 'mqtt';
import { env } from '../config/env.js';

const ROSTER_STATE: Record<DeviceRosterState, onrp.cloud.DeviceRosterEntry.State> = {
  joined: onrp.cloud.DeviceRosterEntry.State.STATE_JOINED,
  known: onrp.cloud.DeviceRosterEntry.State.STATE_KNOWN,
  approved: onrp.cloud.DeviceRosterEntry.State.STATE_APPROVED,
  blocked: onrp.cloud.DeviceRosterEntry.State.STATE_BLOCKED,
};

/**
 * A node's join record for the gateway that asked for it (plan 2.9), or
 * word that the cloud has none.
 */
export type NodeRecordDownlink =
  | { eui64Hex: string; none: true }
  | {
      eui64Hex: string;
      /** As a gateway reported it; the cloud does not read it. */
      joinRecord: Uint8Array;
      /** P-256 x || y (K1); null: the registry has none. */
      publicKey: Uint8Array | null;
      longRdId: number;
      hwModel: number;
    };

/**
 * Downlink publisher, on its own MQTT client so a backpressured uplink
 * subscriber can't delay downlinks. Every payload is a
 * `onrp.cloud.DownlinkEnvelope` (`_001` wire).
 */
@Injectable()
export class MqttPublisherService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('MqttPublisher');
  private client: MqttClient | null = null;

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
   * approved and blocked ones (plan 3.4d1). Retained: the broker replays the latest to a
   * (re-)subscribing gateway, so a reboot needs no "send me the roster".
   */
  async publishDevicesRoster(gatewayCode: string, payload: DevicesRosterPayload): Promise<void> {
    this.publishProto(
      topics.devicesRoster(gatewayCode),
      {
        devicesRoster: {
          networkUuid: payload.networkId,
          generatedAt: dateToTimestamp(payload.generatedAt),
          devices: payload.devices.map((d) => ({
            eui64: hexToBytes(d.eui64Hex),
            serial: d.serial ?? '',
            // 0 = unspecified / none yet.
            hwModel: d.hwModel ?? 0,
            longRdId: d.longRdId ?? 0,
            state: ROSTER_STATE[d.state],
            keyFp: d.keyFpHex ? hexToBytes(d.keyFpHex) : new Uint8Array(0),
          })),
        },
      },
      { retain: true },
    );
  }

  /**
   * The network a gateway runs (plan 2.4). Retained: the gateway gets the
   * latest at every (re-)subscription.
   */
  publishNetworkConfig(gatewayCode: string, config: onrp.cloud.INetworkConfig): void {
    this.publishProto(topics.network(gatewayCode), { networkConfig: config }, { retain: true });
  }

  /**
   * A gateway is gone: the broker forgets what is retained under its code —
   * its NetworkConfig (the network's keys) and the roster from the cloud,
   * its settings report from the gateway itself — on an empty retained
   * message (MQTT 5.0, 3.3.1.3).
   */
  clearRetained(gatewayCode: string): void {
    for (const topic of [
      topics.network(gatewayCode),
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
   * (plan 3.4d2). Not retained: a gateway that reconnects must not open again.
   */
  publishJoinCommand(gatewayCode: string, openS: number): void {
    this.publishProto(topics.joinCommand(gatewayCode), { joinCommand: { openS } });
  }

  /**
   * The answer to a gateway that serves a node without the record of its join
   * (JoinNode CHANGE_NEED, plan 2.9), beside the joining command on `tb/<gw>/join/cmd`.
   * Not retained: the record is a secret and must not stay at the broker; a gateway
   * that missed it asks again.
   */
  publishNodeRecord(gatewayCode: string, r: NodeRecordDownlink): void {
    const eui64 = hexToBytes(r.eui64Hex);
    const record: onrp.cloud.INodeRecord =
      'none' in r
        ? { eui64, none: true }
        : {
            eui64,
            joinRecord: r.joinRecord,
            ...(r.publicKey ? { publicKey: r.publicKey } : {}),
            longRdId: r.longRdId,
            hwModel: r.hwModel,
          };
    this.publishProto(topics.joinCommand(gatewayCode), { joinCommand: { record } });
  }

  /**
   * Diagnostics on for `seconds` (0: off), a round every `intervalS` (plan 6.2).
   * Not retained: a gateway that reconnects is told again by the cloud.
   */
  publishDiagCommand(gatewayCode: string, seconds: number, intervalS: number): void {
    this.publishProto(topics.diagCommand(gatewayCode), {
      diagCommand: { seconds, intervalS },
    });
  }

  /**
   * A command to one node (plan 5.3): its mesh Envelope in a DeviceCommandFrame on
   * `tb/<gw>/dev/<eui64>/cmd`, which the gateway sends down. Not retained.
   * qos (rule Q1): 1, the gateway's radio repeats it until the node
   * confirmed it; 0, best effort.
   */
  publishDeviceCommand(
    gatewayCode: string,
    eui64Hex: string,
    meshEnvelope: Uint8Array,
    qos: 0 | 1 = 0,
  ): void {
    this.publishProto(topics.deviceCommand(gatewayCode, eui64Hex), {
      deviceCommand: { targetEui64: hexToBytes(eui64Hex), meshEnvelope, qos },
    });
  }

  /**
   * A node app's own message for the node (doc/cloud/app-messages.org): its
   * octets in the DeviceCommandFrame's app_message, which the gateway sends
   * as they are on the app's endpoint. Not retained.
   */
  publishAppCommand(gatewayCode: string, eui64Hex: string, message: Uint8Array, qos: 0 | 1): void {
    this.publishProto(topics.deviceCommand(gatewayCode, eui64Hex), {
      deviceCommand: { targetEui64: hexToBytes(eui64Hex), appMessage: message, qos },
    });
  }

  /**
   * A node app's own message to the app's backend, on `app/<eui64>/up`: its
   * octets as the node's app sent them, nothing around them. Not retained.
   */
  publishAppUp(eui64Hex: string, message: Uint8Array): void {
    const topic = appTopics.up(eui64Hex);
    if (!this.client) {
      this.log.error(`publish ${topic} dropped: client not connected`);
      return;
    }
    this.client.publish(topic, Buffer.from(message), { qos: 1 }, (err) => {
      if (err) this.log.error(`publish ${topic} failed: ${err.message}`);
    });
  }

  /**
   * A node update file to a gateway (plan 7.1c): the file as it is (TS 103
   * 874-4 4.2 — its header says its length and image ID), not retained; the
   * gateway writes it to flash piece by piece.
   */
  publishUpdateFile(gatewayCode: string, file: Buffer): void {
    if (!this.client) {
      this.log.error(`update file to ${gatewayCode} dropped: client not connected`);
      return;
    }
    this.client.publish(
      topics.updateFile(gatewayCode),
      file,
      { qos: 1, properties: { contentType: 'application/octet-stream' } },
      (err) => {
        if (err) this.log.error(`update file to ${gatewayCode} failed: ${err.message}`);
      },
    );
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
    if (!this.client) {
      this.log.error(`publish ${topic} dropped: client not connected`);
      return;
    }
    const bytes = onrp.cloud.DownlinkEnvelope.encode({
      ts: dateToTimestamp(new Date()),
      ...payload,
    }).finish();
    this.client.publish(
      topic,
      Buffer.from(bytes),
      { qos: 1, retain: opts?.retain ?? false, properties: { contentType: PROTOBUF_CONTENT_TYPE } },
      (err) => {
        if (err) this.log.error(`publish ${topic} failed: ${err.message}`);
      },
    );
  }
}

function hexToBytes(hex: string): Uint8Array {
  return new Uint8Array(Buffer.from(hex, 'hex'));
}

function dateToTimestamp(d: Date): { seconds: number; nanos: number } {
  const ms = d.getTime();
  return { seconds: Math.floor(ms / 1000), nanos: (ms % 1000) * 1e6 };
}

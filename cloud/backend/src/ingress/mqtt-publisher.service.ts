// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Injectable, Logger, type OnModuleDestroy, type OnModuleInit } from '@nestjs/common';
import { type DeviceJoinedPayload, type DevicesRosterPayload, topics } from '@opennrplus/shared';
import { PROTOBUF_CONTENT_TYPE } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import mqtt, { type MqttClient } from 'mqtt';
import { env } from '../config/env.js';

/**
 * Downlink publisher, on its own MQTT client so a backpressured uplink
 * subscriber can't delay downlinks. Every non-CoJP payload is a
 * `onrp.cloud.DownlinkEnvelope` (`_001` wire); CoJP goes out as opaque
 * OSCORE bytes via `publishOpaque`.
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
   * EUI-64 → serial roster. Retained: the broker replays the latest to a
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
            serial: d.serial,
            // 0 = unspecified / none yet.
            hwModel: d.hwModel ?? 0,
            longRdId: d.longRdId ?? 0,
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

  /** Per-join cache-warming hint next to the retained roster. */
  async publishDeviceJoined(gatewayCode: string, payload: DeviceJoinedPayload): Promise<void> {
    this.publishProto(topics.devicesJoined(gatewayCode), {
      deviceJoined: {
        eui64: hexToBytes(payload.eui64Hex),
        serial: payload.serial,
        joinedAt: dateToTimestamp(payload.joinedAt),
      },
    });
  }

  /** Opaque bytes with an explicit MQTT v5 content-type (CoJP / OSCORE). */
  publishOpaque(topic: string, body: Uint8Array, contentType?: string): void {
    if (!this.client) {
      this.log.error(`publish ${topic} dropped: client not connected`);
      return;
    }
    this.client.publish(
      topic,
      Buffer.from(body),
      { qos: 1, ...(contentType ? { properties: { contentType } } : {}) },
      (err) => {
        if (err) this.log.error(`publish ${topic} failed: ${err.message}`);
      },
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

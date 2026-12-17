// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Injectable, Logger, type OnModuleDestroy } from '@nestjs/common';
import mqtt from 'mqtt';
import { env } from '../config/env.js';

// By then the broker has a changed revocation list (it looks every 2 s,
// infra/mosquitto-run.sh).
const AGAIN_MS = 10_000;

/**
 * Ends a gateway's session at the broker. A revocation list refuses new
 * connections only; the one that is up stays up. But a client ID belongs
 * to one connection at a time — the broker closes the first when a second
 * one comes with the same ID (MQTT 5.0, 3.1.4) — and a gateway's client
 * ID is its code. So the backend connects under that code on its own
 * listener and leaves again.
 */
@Injectable()
export class BrokerSessionService implements OnModuleDestroy {
  private readonly log = new Logger('BrokerSession');
  private readonly timers = new Set<NodeJS.Timeout>();

  /**
   * Now, and once more when the broker has the new list: a gateway that
   * came back in between is out then, and its next connection is refused.
   */
  end(code: string): void {
    this.takeOver(code);
    const timer = setTimeout(() => {
      this.timers.delete(timer);
      this.takeOver(code);
    }, AGAIN_MS);
    timer.unref?.();
    this.timers.add(timer);
  }

  onModuleDestroy(): void {
    for (const timer of this.timers) clearTimeout(timer);
    this.timers.clear();
  }

  private takeOver(code: string): void {
    const client = mqtt.connect(env.MQTT_URL, {
      clientId: code,
      username: env.MQTT_USERNAME,
      password: env.MQTT_PASSWORD,
      protocolVersion: 5,
      // Nothing of the session is kept, and one try is all.
      clean: true,
      reconnectPeriod: 0,
      connectTimeout: 5_000,
    });
    client.on('connect', () => {
      this.log.log(`took the client ID ${code} at the broker: its session there is ended`);
      client.end();
    });
    client.on('error', (err) => {
      this.log.warn(`could not end the session of ${code} at the broker: ${err.message}`);
      client.end(true);
    });
  }
}

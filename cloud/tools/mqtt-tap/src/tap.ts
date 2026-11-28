#!/usr/bin/env tsx
// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * mqtt-tap — decode the MQTT bus (`_001` wire, `tb/…`) to readable JSON.
 *
 * Every payload on the bus is protobuf (`onrp.cloud.{Uplink,Downlink}-
 * Envelope`), so `mosquitto_sub` alone shows binary garbage. This tool
 * subscribes to a topic filter, decodes each frame by topic axis, and
 * pretty-prints it.
 *
 * Usage:
 *   pnpm --filter @opennrplus/mqtt-tap start -- [--broker <url>] [--topic <filter>]
 *
 *   --broker   MQTT URL. Default: mqtt://localhost:1883 (dev Mosquitto).
 *   --topic    Subscription filter. Default: tb/#  (everything).
 *
 * CoJP topics (`…/cojp`, `…/cojp_cmd`) are opaque OSCORE-CBOR — printed
 * as a byte-length summary, not decoded.
 */
import { parseTopic } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import mqtt from 'mqtt';

interface Opts {
  broker: string;
  topic: string;
}

function parseArgs(argv: string[]): Opts {
  const out: Partial<Opts> = {};
  for (let i = 0; i < argv.length; i++) {
    const arg = argv[i];
    const val = argv[i + 1];
    if (arg === '--broker' && val) {
      out.broker = val;
      i++;
    } else if (arg === '--topic' && val) {
      out.topic = val;
      i++;
    }
  }
  return {
    broker: out.broker ?? 'mqtt://localhost:1883',
    topic: out.topic ?? 'tb/#',
  };
}

/** Decode one frame to a plain object, dispatching by topic axis. */
function decode(topic: string, payload: Uint8Array): unknown {
  const parsed = parseTopic(topic);
  if (!parsed) return { error: 'unparseable topic' };

  // CoJP is opaque OSCORE-CBOR — never protobuf.
  if (parsed.leaf === 'cojp' || parsed.leaf === 'cojp_cmd') {
    return { opaque: `OSCORE-CBOR, ${payload.byteLength} bytes` };
  }

  // Uplinks (gateway → cloud): gw/* and dev/{status,event}.
  const isUplink =
    (parsed.kind === 'gw' && (parsed.leaf === 'status' || parsed.leaf === 'event')) ||
    (parsed.kind === 'dev' && (parsed.leaf === 'status' || parsed.leaf === 'event'));

  try {
    if (isUplink) {
      return onrp.cloud.UplinkEnvelope.toObject(onrp.cloud.UplinkEnvelope.decode(payload), {
        enums: String,
        longs: Number,
        bytes: String,
        defaults: false,
      });
    }
    return onrp.cloud.DownlinkEnvelope.toObject(onrp.cloud.DownlinkEnvelope.decode(payload), {
      enums: String,
      longs: Number,
      bytes: String,
      defaults: false,
    });
  } catch (err) {
    return { error: `decode failed: ${(err as Error).message}` };
  }
}

function main(): void {
  const opts = parseArgs(process.argv.slice(2));
  const client = mqtt.connect(opts.broker, { protocolVersion: 5 });

  client.on('connect', () => {
    console.error(`[mqtt-tap] connected to ${opts.broker}, subscribing to ${opts.topic}`);
    client.subscribe(opts.topic, (err) => {
      if (err) {
        console.error(`[mqtt-tap] subscribe failed: ${err.message}`);
        process.exit(1);
      }
    });
  });

  client.on('message', (topic, payload, packet) => {
    const ct =
      (packet as { properties?: { contentType?: string } }).properties?.contentType ?? '(none)';
    const decoded = decode(topic, new Uint8Array(payload));
    console.log(`\n[${new Date().toISOString()}] ${topic}`);
    console.log(`  content-type: ${ct}`);
    console.log(`  decoded: ${JSON.stringify(decoded, null, 2).split('\n').join('\n  ')}`);
  });

  client.on('error', (err) => {
    console.error(`[mqtt-tap] mqtt error: ${err.message}`);
  });
}

main();

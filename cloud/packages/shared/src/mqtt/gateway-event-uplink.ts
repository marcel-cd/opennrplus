// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// GatewayEvent of proto/cloud-uplink_001.proto (tb/<gw>/gw/event): its type
// and its opaque payload, for encoding.ts.

import { onrp } from '../proto/generated/uplinks.js';

export type GatewayEventType = 'boot' | 'ota_progress' | 'error' | 'update_file';

export function gatewayEventTypeToString(t: onrp.cloud.GatewayEvent.Type): GatewayEventType {
  switch (t) {
    case onrp.cloud.GatewayEvent.Type.TYPE_BOOT:
      return 'boot';
    case onrp.cloud.GatewayEvent.Type.TYPE_OTA_PROGRESS:
      return 'ota_progress';
    case onrp.cloud.GatewayEvent.Type.TYPE_ERROR:
      return 'error';
    case onrp.cloud.GatewayEvent.Type.TYPE_UPDATE_FILE:
      return 'update_file'; // plan 7.1c: a node update file stored or not

    default:
      throw new Error(`unknown gateway_event.type=${t}`);
  }
}

// Gateway-event payload is opaque bytes per the proto contract — but
// the firmware convention is to ship a small JSON object inside (e.g.
// `{firmware, reason}` for boot events). Try UTF-8 + JSON-decode and
// return the structured shape so audit rows / UI display the keys
// directly; fall back to `{ rawHex }` only if the bytes don't decode.
export function decodeOpaquePayload(bytes: unknown): Record<string, unknown> {
  const arr = asUint8Array(bytes);
  if (arr.length === 0) return {};
  try {
    const text = new TextDecoder('utf-8', { fatal: true }).decode(arr);
    const parsed: unknown = JSON.parse(text);
    if (parsed !== null && typeof parsed === 'object' && !Array.isArray(parsed)) {
      return parsed as Record<string, unknown>;
    }
    return { value: parsed };
  } catch {
    return { rawHex: bytesToHex(arr) };
  }
}

// `TextDecoder` is a WHATWG global available in both modern browsers
// and Node ≥ 11, but it's not in TypeScript's ES2023 lib. Declare the
// narrow surface we use so @opennrplus/shared stays runtime-neutral without
// pulling in DOM or @types/node.
declare const TextDecoder: {
  new (
    label?: string,
    options?: { fatal?: boolean; ignoreBOM?: boolean },
  ): { decode(input: Uint8Array): string };
};

function asUint8Array(b: unknown): Uint8Array {
  if (b instanceof Uint8Array) return b;
  if (Array.isArray(b)) return new Uint8Array(b as number[]);
  return new Uint8Array(0);
}

function bytesToHex(arr: Uint8Array): string {
  return Array.from(arr, (b) => b.toString(16).padStart(2, '0')).join('');
}

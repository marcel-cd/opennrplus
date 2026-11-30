// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// MQTT topic contract of the `_001` wire (the gateway host speaks it).
//
// Uplink and downlink share the prefix tb/{gatewayCode}/...; the broker ACL
// pins each gateway's mTLS identity to its own prefix.

export const TopicRoot = 'tb' as const;

export const topics = {
  gatewayStatus: (gw: string) => `${TopicRoot}/${gw}/gw/status` as const,
  // Gateway-level lifecycle frames (boot, error, ota_progress of the
  // gateway itself), routed into `gateway_audit`.
  gatewayEvent: (gw: string) => `${TopicRoot}/${gw}/gw/event` as const,
  // Node topics; the third segment is the node's identity EUI-64 as 16
  // lowercase hex chars (`node_registry.eui64`).
  deviceStatus: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/status` as const,
  deviceEvent: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/event` as const,
  // CoJP (RFC 9031) over OSCORE (RFC 8613). Opaque to the gateway; the
  // node has no serial on the wire until the JRC commits, hence the EUI.
  //   cojp      node → cloud: Join_Request, or a management response
  //   cojp_cmd  cloud → node: Join_Response, or a management request,
  //             content-type application/cose; cose-type="cose-encrypt0"
  cojpUplink: (gw: string, eui64Hex: string) => `${TopicRoot}/${gw}/dev/${eui64Hex}/cojp` as const,
  cojpDownlink: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/cojp_cmd` as const,
  // EUI-64 → serial mapping (cloud → gateway). `roster` is retained, so a
  // (re-)subscribing gateway gets the current set; `joined` is a
  // fire-and-forget hint per commit.
  devicesRoster: (gw: string) => `${TopicRoot}/${gw}/devices/roster` as const,
  devicesJoined: (gw: string) => `${TopicRoot}/${gw}/devices/joined` as const,
  // The network the gateway runs (cloud → gateway, retained; plan 2.4).
  network: (gw: string) => `${TopicRoot}/${gw}/network` as const,

  allUplinks: (gw: string) => `${TopicRoot}/${gw}/#` as const,
  allDeviceEvents: () => `${TopicRoot}/+/dev/+/event` as const,
  allDeviceStatus: () => `${TopicRoot}/+/dev/+/status` as const,
  allGatewayStatus: () => `${TopicRoot}/+/gw/status` as const,
  allGatewayEvents: () => `${TopicRoot}/+/gw/event` as const,
  allCojp: () => `${TopicRoot}/+/dev/+/cojp` as const,
};

export interface ParsedTopic {
  root: 'tb';
  gatewayCode: string;
  kind: 'gw' | 'dev' | 'devices';
  // Set for every `dev/<eui64>/...` topic.
  eui64Hex?: string;
  leaf: 'status' | 'event' | 'cojp' | 'cojp_cmd' | 'roster' | 'joined';
}

/** Parse a topic string; null if it is not part of the contract. */
export function parseTopic(topic: string): ParsedTopic | null {
  const parts = topic.split('/');
  if (parts.length < 3 || parts[0] !== TopicRoot) return null;

  const gatewayCode = parts[1];
  const kind = parts[2];
  if (!gatewayCode) return null;

  if (kind === 'gw' && parts.length === 4) {
    const leaf = parts[3];
    if (leaf === 'status' || leaf === 'event') {
      return { root: 'tb', gatewayCode, kind: 'gw', leaf };
    }
  }

  if (kind === 'devices' && parts.length === 4) {
    const leaf = parts[3];
    if (leaf === 'roster' || leaf === 'joined') {
      return { root: 'tb', gatewayCode, kind: 'devices', leaf };
    }
  }

  if (kind === 'dev' && parts.length === 5) {
    const eui64Hex = parts[3];
    const leaf = parts[4];
    // Reject malformed EUIs here so the SQL bind never sees junk.
    if (!eui64Hex || !/^[0-9a-f]{16}$/.test(eui64Hex)) return null;
    if (leaf === 'status' || leaf === 'event' || leaf === 'cojp' || leaf === 'cojp_cmd') {
      return { root: 'tb', gatewayCode, kind: 'dev', eui64Hex, leaf };
    }
  }

  return null;
}

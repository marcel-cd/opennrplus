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
  // The gateway's join server: its registry and join log (plan 3.4b).
  gatewayJoin: (gw: string) => `${TopicRoot}/${gw}/gw/join` as const,
  // The gateway's diagnostics, one section per message (plan 6.2).
  gatewayDiag: (gw: string) => `${TopicRoot}/${gw}/gw/diag` as const,
  // What the gateway was built with, retained (plan 4.10b).
  gatewaySettings: (gw: string) => `${TopicRoot}/${gw}/gw/settings` as const,
  // Node topics; the third segment is the node's identity EUI-64 as 16
  // lowercase hex chars (`node_registry.eui64`).
  deviceStatus: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/status` as const,
  deviceEvent: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/event` as const,
  // The joined nodes (cloud → gateway), retained, so a (re-)subscribing
  // gateway gets the current set. The join itself runs at the gateway
  // (doc/join/protocol.org); nothing of it passes through the cloud.
  devicesRoster: (gw: string) => `${TopicRoot}/${gw}/devices/roster` as const,
  // The network the gateway runs (cloud → gateway, retained; plan 2.4).
  network: (gw: string) => `${TopicRoot}/${gw}/network` as const,
  // Joining opened or closed by the operator (plan 3.4d2), and a node's
  // join record for the gateway that asked for it (plan 2.9); cloud →
  // gateway, not retained.
  joinCommand: (gw: string) => `${TopicRoot}/${gw}/join/cmd` as const,
  // Diagnostics on for a time, 0 off (cloud → gateway, not retained;
  // plan 6.2).
  diagCommand: (gw: string) => `${TopicRoot}/${gw}/diag/cmd` as const,
  // The node update (plan 7.1c): the file as it is, and the control, retained.
  updateFile: (gw: string) => `${TopicRoot}/${gw}/update/file` as const,
  updateControl: (gw: string) => `${TopicRoot}/${gw}/update/control` as const,
  // A command to one node (cloud → gateway → node, not retained; plan 5.3):
  // a DeviceCommandFrame, the gateway sends its Envelope down.
  deviceCommand: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/cmd` as const,

  allUplinks: (gw: string) => `${TopicRoot}/${gw}/#` as const,
  allDeviceEvents: () => `${TopicRoot}/+/dev/+/event` as const,
  allDeviceStatus: () => `${TopicRoot}/+/dev/+/status` as const,
  allGatewayStatus: () => `${TopicRoot}/+/gw/status` as const,
  allGatewayEvents: () => `${TopicRoot}/+/gw/event` as const,
};

export interface ParsedTopic {
  root: 'tb';
  gatewayCode: string;
  kind: 'gw' | 'dev' | 'devices';
  // Set for every `dev/<eui64>/...` topic.
  eui64Hex?: string;
  leaf: 'status' | 'event' | 'join' | 'diag' | 'settings' | 'roster' | 'update';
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
    if (
      leaf === 'status' ||
      leaf === 'event' ||
      leaf === 'join' ||
      leaf === 'diag' ||
      leaf === 'settings'
    ) {
      return { root: 'tb', gatewayCode, kind: 'gw', leaf };
    }
  }

  if (kind === 'devices' && parts.length === 4) {
    const leaf = parts[3];
    if (leaf === 'roster') {
      return { root: 'tb', gatewayCode, kind: 'devices', leaf };
    }
  }

  if (kind === 'dev' && parts.length === 5) {
    const eui64Hex = parts[3];
    const leaf = parts[4];
    // Reject malformed EUIs here so the SQL bind never sees junk.
    if (!eui64Hex || !/^[0-9a-f]{16}$/.test(eui64Hex)) return null;
    // update: the node's word on the software update (plan 7.1c).
    if (leaf === 'status' || leaf === 'event' || leaf === 'update') {
      return { root: 'tb', gatewayCode, kind: 'dev', eui64Hex, leaf };
    }
  }

  return null;
}

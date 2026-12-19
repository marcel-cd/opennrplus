// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
  // The gateway's join server: its registry and join log.
  gatewayJoin: (gw: string) => `${TopicRoot}/${gw}/gw/join` as const,
  // The gateway's diagnostics, one section per message.
  gatewayDiag: (gw: string) => `${TopicRoot}/${gw}/gw/diag` as const,
  // What the gateway was built with, retained.
  gatewaySettings: (gw: string) => `${TopicRoot}/${gw}/gw/settings` as const,
  // A node's message to a node under another gateway, and the word on one
  // sent down here (gateway → cloud): onrp.peer (rule D2).
  gatewayPeer: (gw: string) => `${TopicRoot}/${gw}/gw/peer` as const,
  // The gateway's own update (cloud → gateway, QoS 1, not retained): its
  // image as it is (rule U1, doc/gateway/update.org).
  gatewayImage: (gw: string) => `${TopicRoot}/${gw}/gw/image` as const,
  // Node topics; the third segment is the node's identity EUI-64 as 16
  // lowercase hex chars (`node_registry.eui64`).
  deviceStatus: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/status` as const,
  deviceEvent: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/event` as const,
  // The node app's own message (ONRP_CVG_EP_APP), unread by the gateway
  // and the cloud: passed on to the app's backend (doc/cloud/app-messages.org).
  deviceApp: (gw: string, eui64Hex: string) => `${TopicRoot}/${gw}/dev/${eui64Hex}/app` as const,
  // What became of a message to the node that the cloud sent with a
  // reference (DeviceCommandResult).
  deviceSent: (gw: string, eui64Hex: string) => `${TopicRoot}/${gw}/dev/${eui64Hex}/sent` as const,
  // The joined nodes (cloud → gateway), retained, so a (re-)subscribing
  // gateway gets the current set. The join itself runs at the gateway
  // (doc/join/protocol.org); nothing of it passes through the cloud.
  devicesRoster: (gw: string) => `${TopicRoot}/${gw}/devices/roster` as const,
  // What the cloud asks of the network the gateway runs (cloud → gateway,
  // retained): NetworkConfig.
  network: (gw: string) => `${TopicRoot}/${gw}/network` as const,
  // The network the gateway runs, from the gateway that runs it (gateway →
  // cloud, retained): NetworkState, with its keys (doc/architecture.org J3).
  networkState: (gw: string) => `${TopicRoot}/${gw}/network/state` as const,
  // Joining opened or closed by the operator, and a node's
  // join record for the gateway that asked for it; cloud →
  // gateway, not retained.
  joinCommand: (gw: string) => `${TopicRoot}/${gw}/join/cmd` as const,
  // Diagnostics on for a time, 0 off (cloud → gateway, not retained).
  diagCommand: (gw: string) => `${TopicRoot}/${gw}/diag/cmd` as const,
  // A node's message from under another gateway, or the word on one a node
  // here sent (cloud → gateway, QoS 1, not retained): onrp.peer (rule D2).
  peerCommand: (gw: string) => `${TopicRoot}/${gw}/peer/cmd` as const,
  // The node update: the file as it is, and the control, retained.
  updateFile: (gw: string) => `${TopicRoot}/${gw}/update/file` as const,
  updateControl: (gw: string) => `${TopicRoot}/${gw}/update/control` as const,
  // A command to one node (cloud → gateway → node, not retained):
  // a DeviceCommandFrame, the gateway sends its Envelope down.
  deviceCommand: (gw: string, eui64Hex: string) =>
    `${TopicRoot}/${gw}/dev/${eui64Hex}/cmd` as const,

  allUplinks: (gw: string) => `${TopicRoot}/${gw}/#` as const,
  allDeviceApp: () => `${TopicRoot}/+/dev/+/app` as const,
  allDeviceEvents: () => `${TopicRoot}/+/dev/+/event` as const,
  allDeviceStatus: () => `${TopicRoot}/+/dev/+/status` as const,
  allGatewayStatus: () => `${TopicRoot}/+/gw/status` as const,
  allGatewayEvents: () => `${TopicRoot}/+/gw/event` as const,
};

export interface ParsedTopic {
  root: 'tb';
  gatewayCode: string;
  kind: 'gw' | 'dev' | 'devices' | 'network';
  // Set for every `dev/<eui64>/...` topic.
  eui64Hex?: string;
  leaf:
    | 'status'
    | 'event'
    | 'join'
    | 'diag'
    | 'settings'
    | 'roster'
    | 'update'
    | 'app'
    | 'sent'
    | 'peer'
    | 'state';
}

// The app's backend (doc/cloud/app-messages.org), on the broker's app
// listener: a node's messages as its app sent them, the backend's to it,
// and what became of one the backend sent confirmed (`delivered` or
// `not delivered`). No gateway in them: the cloud sends a message by the
// one that heard the node last.
export const AppRoot = 'app' as const;
export const appTopics = {
  up: (eui64Hex: string) => `${AppRoot}/${eui64Hex}/up` as const,
  down: (eui64Hex: string) => `${AppRoot}/${eui64Hex}/down` as const,
  sent: (eui64Hex: string) => `${AppRoot}/${eui64Hex}/sent` as const,
  allDown: () => `${AppRoot}/+/down` as const,
};

/** The node of an `app/<eui64>/down` topic, null if it is not one. */
export function parseAppDown(topic: string): string | null {
  const m = /^app\/([0-9a-f]{16})\/down$/.exec(topic);
  return m ? (m[1] ?? null) : null;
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
      leaf === 'settings' ||
      leaf === 'peer'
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

  // The gateway's own network (NetworkState); `tb/<gw>/network` alone is
  // the cloud's NetworkConfig to it, no uplink.
  if (kind === 'network' && parts.length === 4 && parts[3] === 'state') {
    return { root: 'tb', gatewayCode, kind: 'network', leaf: 'state' };
  }

  if (kind === 'dev' && parts.length === 5) {
    const eui64Hex = parts[3];
    const leaf = parts[4];
    // Reject malformed EUIs here so the SQL bind never sees junk.
    if (!eui64Hex || !/^[0-9a-f]{16}$/.test(eui64Hex)) return null;
    // update: the node's word on the software update; app: the app's
    // own message (doc/cloud/app-messages.org); sent: what became of a
    // message to it.
    if (
      leaf === 'status' ||
      leaf === 'event' ||
      leaf === 'update' ||
      leaf === 'app' ||
      leaf === 'sent'
    ) {
      return { root: 'tb', gatewayCode, kind: 'dev', eui64Hex, leaf };
    }
  }

  return null;
}

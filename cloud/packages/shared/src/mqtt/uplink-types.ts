// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// What the uplinks decode to (encoding.ts): one shape per topic.

import type { AirtimeProfileReport } from '../entities/network-config.js';
import type { GatewaySettingsReport } from '../entities/settings.js';
import type { DecodedDiag } from './diag-uplink.js';
import type { GatewayEventType } from './gateway-event-uplink.js';
import type { DecodedJoinLog, DecodedJoinNode, JoinHow } from './join-uplink.js';
import type { DecodedNetworkState } from './network-state-uplink.js';
import type { DecodedPeerMessage, DecodedPeerWord } from './peer-uplink.js';

export type { DecodedPeerMessage, DecodedPeerWord } from './peer-uplink.js';

// ── Protobuf decode → internal shape ───────────────────────────────

export interface DecodedGatewayStatus {
  ts: Date;
  gatewayCode: string;
  firmware: string;
  /** Its radio's image version; absent until the host knows it. */
  radioFirmware?: string;
  uptimeSec: number;
  nodeCount: number;
  meshDepth: number;
  region?: string;
  // Compiled-in hardware-model code; 0 = unset (the registry's model applies).
  hwModel: number;
  /** Joining: seconds left, 0 closed, -1 until closed. */
  joiningLeftSec: number;
  joiningHow?: JoinHow;
  /** Its airtime profiles, when this status carries them. */
  airtime?: AirtimeProfileReport[];
}

export interface DecodedGatewayEvent {
  ts: Date;
  type: GatewayEventType;
  payload: Record<string, unknown>;
}

/** Gateway-added link context from `GatewayDeviceFrame`; any field may be absent. */
export interface GatewayLinkContext {
  /** Gateway wall-clock when the mesh frame arrived. */
  receivedAt?: Date;
  /** Last-hop signal at the gateway's radio, dBm. */
  meshRssiDbm?: number;
  /** Last-hop link quality indicator, 0-255. */
  meshLqi?: number;
  /** Hops from the node to the gateway; 1 = direct child. */
  hopCount?: number;
  /** How long the message was on its way to the gateway's radio, ms. */
  meshDelayMs?: number;
  /** EUI-64 of the upstream neighbour, 8 bytes. */
  upstreamNeighborEui64?: Uint8Array;
}

export interface DecodedDeviceStatus {
  ts: Date;
  deviceCode?: string;
  battery: number;
  signal: number;
  firmware?: string;
  meshDepth?: number;
  /** Adaptive TX power toward the parent, dBm (proto3: absent = 0). */
  txPowerToParentDbm: number;
  /** Path loss to the parent, dB. */
  parentPathLossDb: number;
  /** Power of the node's ACKs and broadcasts, dBm. */
  ackBroadcastTxPowerDbm: number;
}

/** The demo node's sensors (OnrpSensorReport); absent: not read. */
export interface DecodedSensorReport {
  ts: Date;
  temperatureCc?: number;
  humidityCpct?: number;
  pressurePa?: number;
  gasOhm?: number;
  batteryMv?: number;
  charging?: boolean;
  uptimeSec: number;
  /** The events' outbox: events waiting, events a full ring dropped. */
  outboxPending?: number;
  outboxLost?: number;
}

/**
 * A button press or motion at the node (OnrpNodeEvent). From the
 * node's outbox (rule Q1) it has the ring's name and its
 * number in it — a repeat carries the same two — and, while the node's
 * clock still knows, its age when this copy was sent.
 */
export interface DecodedNodeEvent {
  ts: Date;
  kind: 'button' | 'motion';
  uptimeSec: number;
  outbox?: { epoch: number; seq: number };
  ageSec?: number;
}

export interface DecodedNodeUpdate {
  ts: Date;
  processId: number;
  imageId: number;
  state: 'receiving' | 'waiting' | 'has_file' | 'installing' | 'failed' | 'not_in';
  percent: number;
  forThisNode: boolean;
  headerRead: boolean;
  reason?: 'no_key' | 'wrong_key' | 'bad_image' | 'no_room' | 'flash_error' | 'not_started';
}

export interface DecodedNodeInfo {
  ts: Date;
  hwModel: number;
  firmware: string;
  build?: string;
}

/**
 * The node app's own message: its octets as the app sent them
 * (doc/cloud/app-messages.org).
 */
export interface DecodedAppMessage {
  ts: Date;
  message: Uint8Array;
}

/**
 * What became of a message to a node the cloud sent with a reference
 * (DeviceCommandFrame.ref): the node confirmed it, or its link took it
 * (QoS 0) — or it was given up or refused.
 */
export interface DecodedCommandResult {
  ts: Date;
  ref: number;
  delivered: boolean;
}

/**
 * One uplink, decoded. `link`: what the gateway added to a node's frame
 * (GatewayDeviceFrame) — on every such frame, empty when the gateway
 * says nothing.
 */
export type DecodedUplink = DecodedUplinkData & { link?: GatewayLinkContext };

type DecodedUplinkData =
  | { kind: 'gw/status'; data: DecodedGatewayStatus }
  | { kind: 'dev/app'; data: DecodedAppMessage }
  | { kind: 'gw/event'; data: DecodedGatewayEvent }
  | { kind: 'dev/status'; data: DecodedDeviceStatus }
  | { kind: 'dev/sensor'; data: DecodedSensorReport }
  | { kind: 'dev/info'; data: DecodedNodeInfo }
  | { kind: 'dev/update'; data: DecodedNodeUpdate }
  | { kind: 'dev/node-event'; data: DecodedNodeEvent }
  | { kind: 'dev/sent'; data: DecodedCommandResult }
  | { kind: 'gw/join-node'; data: DecodedJoinNode }
  | { kind: 'gw/join-log'; data: DecodedJoinLog }
  | { kind: 'gw/diag'; data: DecodedDiag }
  | { kind: 'dev/diag'; data: DecodedDiag }
  | { kind: 'gw/settings'; data: GatewaySettingsReport & { ts: Date } }
  | { kind: 'gw/peer-message'; data: DecodedPeerMessage }
  | { kind: 'gw/peer-word'; data: DecodedPeerWord }
  | { kind: 'network/state'; data: DecodedNetworkState };

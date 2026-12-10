// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// What the uplinks decode to (encoding.ts): one shape per topic.

import type { AirtimeProfileReport } from '../entities/network-config.js';
import type { GatewaySettingsReport } from '../entities/settings.js';
import type { DecodedDiag } from './diag-uplink.js';
import type { GatewayEventType } from './gateway-event-uplink.js';
import type { DecodedJoinLog, DecodedJoinNode, JoinHow } from './join-uplink.js';

// ── Protobuf decode → internal shape ───────────────────────────────

export interface DecodedGatewayStatus {
  ts: Date;
  gatewayCode: string;
  firmware: string;
  uptimeSec: number;
  nodeCount: number;
  meshDepth: number;
  region?: string;
  // Compiled-in hardware-model code; 0 = unset (the registry's model applies).
  hwModel: number;
  /** Joining (plan 3.4d2): seconds left, 0 closed, -1 until closed. */
  joiningLeftSec: number;
  joiningHow?: JoinHow;
  /** Its airtime profiles (plan 4.7), when this status carries them. */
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
  gatewayContext: GatewayLinkContext;
}

/** The demo node's sensors (OnrpSensorReport, plan 5.4); absent: not read. */
export interface DecodedSensorReport {
  ts: Date;
  temperatureCc?: number;
  humidityCpct?: number;
  pressurePa?: number;
  gasOhm?: number;
  batteryMv?: number;
  charging?: boolean;
  uptimeSec: number;
  /** The events' outbox (plan 4.5f): events waiting, events a full ring dropped. */
  outboxPending?: number;
  outboxLost?: number;
}

/**
 * A button press or motion at the node (OnrpNodeEvent, plan 5.4). From the
 * node's outbox (plan 4.5f, rule Q1) it has the ring's name and its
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
  reason?: 'no_key' | 'wrong_key' | 'bad_image' | 'no_room' | 'flash_error';
}

export interface DecodedNodeInfo {
  ts: Date;
  hwModel: number;
  firmware: string;
  build?: string;
}

/** The node app's own message: its octets as the app sent them (02 1.8). */
export interface DecodedAppMessage {
  ts: Date;
  message: Uint8Array;
}

export type DecodedUplink =
  | { kind: 'gw/status'; data: DecodedGatewayStatus }
  | { kind: 'dev/app'; data: DecodedAppMessage }
  | { kind: 'gw/event'; data: DecodedGatewayEvent }
  | { kind: 'dev/status'; data: DecodedDeviceStatus }
  | { kind: 'dev/sensor'; data: DecodedSensorReport }
  | { kind: 'dev/info'; data: DecodedNodeInfo }
  | { kind: 'dev/update'; data: DecodedNodeUpdate }
  | { kind: 'dev/node-event'; data: DecodedNodeEvent }
  | { kind: 'gw/join-node'; data: DecodedJoinNode }
  | { kind: 'gw/join-log'; data: DecodedJoinLog }
  | { kind: 'gw/diag'; data: DecodedDiag }
  | { kind: 'dev/diag'; data: DecodedDiag }
  | { kind: 'gw/settings'; data: GatewaySettingsReport & { ts: Date } };

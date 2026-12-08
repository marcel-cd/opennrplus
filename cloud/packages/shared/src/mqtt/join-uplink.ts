// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// The gateway's join server reports (plan 3.4b, doc/gateway/join-server.org):
// JoinNode and JoinLogEntry of proto/cloud-uplink_001.proto, on
// tb/<gw>/gw/join, decoded to the shape JoinNodeUplink / JoinLogUplink
// (payloads.ts) validate.

import { onrp } from '../proto/generated/uplinks.js';

export type JoinNodeChange =
  | 'admitted'
  | 'rejoined'
  | 'removed'
  | 'sync'
  | 'pending'
  | 'keys'
  // Plan 2.9: the node's join record moved on; the gateway has none and asks for it.
  | 'record'
  | 'need';
export type JoinHow = 'local' | 'remote' | 'known';
export type JoinLogEvent =
  | 'admitted'
  | 'rejoined'
  | 'pending'
  | 'refused'
  | 'edhoc_failed'
  | 'removed'
  | 'window_open'
  | 'window_closed';

export interface DecodedJoinNode {
  ts: Date;
  change: JoinNodeChange;
  eui64Hex: string;
  /** P-256 x || y as 128 hex chars; absent for a removal. */
  publicKeyHex?: string;
  longRdId: number;
  hwModel: number;
  how?: JoinHow;
  /** The newest Key Index of the network's MAC keys the node holds (plan 5.5). */
  keyIndex: number;
  /** The gateway's record of the node's join (plan 2.9), hex; the cloud does not read it. */
  joinRecordHex?: string;
}

export interface DecodedJoinLog {
  ts: Date;
  seq: number;
  /** Unix seconds, or the gateway's uptime below 10^9. */
  t: number;
  event: JoinLogEvent;
  eui64Hex?: string;
  detail: number;
  reason?: string;
  /** The window's events: Local or Remote (plan 3.4d2). */
  how?: JoinHow;
}

const CHANGES: Record<number, JoinNodeChange> = {
  [onrp.cloud.JoinNode.Change.CHANGE_ADMITTED]: 'admitted',
  [onrp.cloud.JoinNode.Change.CHANGE_REJOINED]: 'rejoined',
  [onrp.cloud.JoinNode.Change.CHANGE_REMOVED]: 'removed',
  [onrp.cloud.JoinNode.Change.CHANGE_SYNC]: 'sync',
  [onrp.cloud.JoinNode.Change.CHANGE_PENDING]: 'pending',
  [onrp.cloud.JoinNode.Change.CHANGE_KEYS]: 'keys',
  [onrp.cloud.JoinNode.Change.CHANGE_RECORD]: 'record',
  [onrp.cloud.JoinNode.Change.CHANGE_NEED]: 'need',
};

export const HOWS: Record<number, JoinHow> = {
  [onrp.cloud.JoinNode.How.HOW_LOCAL]: 'local',
  [onrp.cloud.JoinNode.How.HOW_REMOTE]: 'remote',
  [onrp.cloud.JoinNode.How.HOW_KNOWN]: 'known',
};

const EVENTS: Record<number, JoinLogEvent> = {
  [onrp.cloud.JoinLogEntry.Event.EVENT_ADMITTED]: 'admitted',
  [onrp.cloud.JoinLogEntry.Event.EVENT_REJOINED]: 'rejoined',
  [onrp.cloud.JoinLogEntry.Event.EVENT_PENDING]: 'pending',
  [onrp.cloud.JoinLogEntry.Event.EVENT_REFUSED]: 'refused',
  [onrp.cloud.JoinLogEntry.Event.EVENT_EDHOC_FAILED]: 'edhoc_failed',
  [onrp.cloud.JoinLogEntry.Event.EVENT_REMOVED]: 'removed',
  [onrp.cloud.JoinLogEntry.Event.EVENT_WINDOW_OPEN]: 'window_open',
  [onrp.cloud.JoinLogEntry.Event.EVENT_WINDOW_CLOSED]: 'window_closed',
};

function hex(bytes: Uint8Array | null | undefined): string | undefined {
  if (!bytes || bytes.length === 0) return undefined;
  return Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');
}

/** The `join_node` variant; throws on an unknown change. */
export function decodeJoinNode(n: onrp.cloud.IJoinNode, ts: Date): DecodedJoinNode {
  const change = CHANGES[n.change ?? 0];
  if (!change) throw new Error(`join_node.change ${n.change} unknown`);
  const how = HOWS[n.how ?? 0];
  const key = hex(n.publicKey);
  const record = hex(n.joinRecord);
  return {
    ts,
    change,
    eui64Hex: hex(n.eui64) ?? '',
    ...(key ? { publicKeyHex: key } : {}),
    longRdId: n.longRdId ?? 0,
    hwModel: n.hwModel ?? 0,
    ...(how ? { how } : {}),
    keyIndex: n.keyIndex ?? 0,
    ...(record ? { joinRecordHex: record } : {}),
  };
}

/** The `join_log` variant; throws on an unknown event. */
export function decodeJoinLog(l: onrp.cloud.IJoinLogEntry, ts: Date): DecodedJoinLog {
  const event = EVENTS[l.event ?? 0];
  if (!event) throw new Error(`join_log.event ${l.event} unknown`);
  const eui = hex(l.eui64);
  const how = HOWS[l.how ?? 0];
  return {
    ts,
    seq: l.seq ?? 0,
    t: l.t ?? 0,
    event,
    ...(eui ? { eui64Hex: eui } : {}),
    detail: l.detail ?? 0,
    ...(l.reason ? { reason: l.reason } : {}),
    ...(how ? { how } : {}),
  };
}

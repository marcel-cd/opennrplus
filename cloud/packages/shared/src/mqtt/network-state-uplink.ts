// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The network a gateway runs (NetworkState, retained on
// tb/<gw>/network/state; doc/architecture.org J3): what the cloud shows of
// it and keeps as its backup. Carries the network's keys: never logged.

import { onrp } from '../proto/generated/uplinks.js';

/** other_index of "no second pair". */
export const NO_OTHER_KEY_INDEX = 0xff;

export interface DecodedNetworkState {
  ts: Date;
  /** The 32-bit DECT NR+ Network ID (TS 103 636-4 4.2.3.1). */
  networkId: number;
  /** The gateway's own Long RD ID, the sink's (TS 103 636-4 4.2.3.2). */
  sinkLongRdId: number;
  /** The pair the radio seals with and its Key Index (TS 103 636-4 5.9.1, 6.4.3.1). */
  keyIndex: number;
  macIntegrityKey: Uint8Array;
  macCipherKey: Uint8Array;
  /** The second pair of a key change (K2); null: none (other_index 0xFF). */
  other: { index: number; integrityKey: Uint8Array; cipherKey: Uint8Array } | null;
  /** Where a key change stands (K2), how long since that phase began, why it began. */
  phase: 'none' | 'handing_out' | 'grace';
  phaseS: number;
  reason: string;
  /** The join servers' P-256 private key the nodes pinned (K1), 32 octets. */
  joinKey: Uint8Array;
  /** The Long RD IDs the gateway gives its nodes. */
  longRdFirst: number;
  longRdLast: number;
  /** The settings version the gateway counts (rule C2). */
  settingsVersion: number;
  /** NetworkConfig.rekey_requests it took last. */
  rekeyRequests: number;
  /** The nodes in its registry. */
  nodes: number;
  /** The operating channel; 0: the radio scans. */
  channel: number;
}

const PHASES: Record<number, DecodedNetworkState['phase']> = {
  [onrp.cloud.NetworkState.Phase.NONE]: 'none',
  [onrp.cloud.NetworkState.Phase.HANDING_OUT]: 'handing_out',
  [onrp.cloud.NetworkState.Phase.GRACE]: 'grace',
};

const bytes = (b: Uint8Array | null | undefined): Uint8Array => new Uint8Array(b ?? []);

/** Throws on a phase this generation does not know: shown wrong is worse than dropped. */
export function decodeNetworkState(s: onrp.cloud.INetworkState, ts: Date): DecodedNetworkState {
  const phase = PHASES[s.phase ?? 0];
  if (!phase) throw new Error(`network_state.phase ${s.phase} unknown`);
  const otherIndex = s.otherIndex ?? 0;
  const otherIntegrity = bytes(s.otherIntegrityKey);
  const otherCipher = bytes(s.otherCipherKey);
  // A second pair only with an index of TS 103 636-4 6.4.3.1 (0..3) and both keys.
  const other =
    otherIndex !== NO_OTHER_KEY_INDEX &&
    otherIndex <= 3 &&
    otherIntegrity.length === 16 &&
    otherCipher.length === 16
      ? { index: otherIndex, integrityKey: otherIntegrity, cipherKey: otherCipher }
      : null;
  return {
    ts,
    networkId: (s.networkId ?? 0) >>> 0,
    sinkLongRdId: (s.sinkLongRdId ?? 0) >>> 0,
    keyIndex: s.keyIndex ?? 0,
    macIntegrityKey: bytes(s.macIntegrityKey),
    macCipherKey: bytes(s.macCipherKey),
    other,
    phase,
    phaseS: s.phaseS ?? 0,
    reason: s.reason ?? '',
    joinKey: bytes(s.joinKey),
    longRdFirst: (s.longRdFirst ?? 0) >>> 0,
    longRdLast: (s.longRdLast ?? 0) >>> 0,
    settingsVersion: s.settingsVersion ?? 0,
    rekeyRequests: s.rekeyRequests ?? 0,
    nodes: s.nodes ?? 0,
    channel: s.channel ?? 0,
  };
}

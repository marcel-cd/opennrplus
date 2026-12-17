// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The owner's NetworkState (doc/architecture.org J3) into the network row:
 * the rules without a database. Never a key in a message.
 */

import type { DecodedNetworkState } from '@opennrplus/shared/mqtt/encoding';
import type { NetworkRow, network } from '../db/schema/network.js';
import { LONG_RD_BLOCK_MAX, LONG_RD_BLOCK_SIZE } from '../gateways/join-network.js';

/** A Network ID with neither its 24 MSB nor its 8 LSB zero (TS 103 636-4 4.2.3.1). */
export function validNetworkId(id: number): boolean {
  return (id & 0xff) !== 0 && id >>> 8 !== 0;
}

/** Why a state is not taken; null: taken. */
export function stateProblem(s: DecodedNetworkState): string | null {
  if (!validNetworkId(s.networkId)) {
    return `Network ID 0x${s.networkId.toString(16)} is not one (TS 103 636-4 4.2.3.1)`;
  }
  if (s.keyIndex > 3) return `Key Index ${s.keyIndex} is not 0..3 (TS 103 636-4 6.4.3.1)`;
  if (s.macIntegrityKey.length !== 16 || s.macCipherKey.length !== 16) {
    return 'its MAC keys are not 16 octets each';
  }
  if (s.joinKey.length !== 32) return 'its join key is not 32 octets';
  if (s.sinkLongRdId === 0) return 'it names no sink Long RD ID';
  return null;
}

type NetworkPatch = Partial<typeof network.$inferInsert>;

/**
 * What the row takes of a state: the network, its key change (the phase's
 * start: `phase_s` before now), what the owner reports beside. A second
 * pair only while it has one (other_index 0xFF: none, shared decoder).
 */
export function stateToRow(s: DecodedNetworkState, now: Date): NetworkPatch {
  const phase = s.phase === 'none' ? null : s.phase;
  return {
    networkId: s.networkId,
    macIntegrityKey: s.macIntegrityKey,
    macCipherKey: s.macCipherKey,
    keyIndex: s.keyIndex,
    otherKeyIndex: s.other?.index ?? null,
    otherIntegrityKey: s.other?.integrityKey ?? null,
    otherCipherKey: s.other?.cipherKey ?? null,
    rekeyPhase: phase,
    rekeyPhaseAt: phase ? new Date(now.getTime() - s.phaseS * 1000) : null,
    rekeyReason: phase ? s.reason : null,
    joinKey: s.joinKey,
    sinkLongRdId: s.sinkLongRdId,
    longRdFirst: s.longRdFirst || null,
    longRdLast: s.longRdLast || null,
    settingsVersion: s.settingsVersion,
    nodes: s.nodes,
    stateAt: now,
  };
}

const same = (a: Uint8Array | null | undefined, b: Uint8Array | null | undefined): boolean =>
  (a == null && b == null) || (a != null && b != null && Buffer.from(a).equals(Buffer.from(b)));

/**
 * Whether a follower's NetworkConfig changes with it: the network's fields
 * and the settings version the owner counts (its nodes take a setting by
 * that number, C2), not the phase.
 */
export function networkChanged(row: NetworkRow, p: NetworkPatch): boolean {
  return !(
    row.networkId === p.networkId &&
    row.settingsVersion === p.settingsVersion &&
    row.keyIndex === p.keyIndex &&
    row.otherKeyIndex === p.otherKeyIndex &&
    same(row.macIntegrityKey, p.macIntegrityKey) &&
    same(row.macCipherKey, p.macCipherKey) &&
    same(row.otherIntegrityKey, p.otherIntegrityKey) &&
    same(row.otherCipherKey, p.otherCipherKey) &&
    same(row.joinKey, p.joinKey)
  );
}

/** The block a range is (block b: b × 0x100 .. b × 0x100 + 0xFF); null: it is none. */
export function blockOf(first: number, last: number): number | null {
  const b = first / LONG_RD_BLOCK_SIZE;
  return Number.isInteger(b) && b >= 1 && b <= LONG_RD_BLOCK_MAX && last === first + 0xff
    ? b
    : null;
}

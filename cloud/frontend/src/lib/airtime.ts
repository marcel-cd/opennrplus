// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NetworkSettingsView } from '@opennrplus/shared';

/**
 * The frame as the gateways' settings describe it (TS 103 636-4 4.3: a
 * 10 ms frame of 24 slots, 48 subslots of 208 µs at μ = 1), and the air a
 * network reserves whether it is used or not. The gateway's own frame map
 * (fmap, live) may differ by the last-minute scan; these are the plan.
 */
export const SUBSLOTS = 48;
export const FRAME_MS = 10;

/** A key's running value as the gateways report it. */
export function keyValue(v: NetworkSettingsView | undefined, name: string): number | null {
  return v?.keys.find((k) => k.name === name)?.value ?? null;
}

export function appValue(v: NetworkSettingsView | undefined, name: string): number | null {
  return v?.app.find((k) => k.name === name)?.value ?? null;
}

export interface FramePlan {
  partLen: number;
  /** A block: one part up, one down (fmap pitch). */
  pitch: number;
  doorStart: number;
  doorLen: number;
  doorEvery: number;
  beaconLen: number;
  respStart: number;
  clusterMs: number;
  networkMs: number;
}

/**
 * The layout fmap.c makes: the beacon area first, the door after it on
 * a block boundary, the answers to random access in the last block.
 */
export function framePlan(v: NetworkSettingsView | undefined, beaconLen = 4): FramePlan | null {
  const f = v?.fixed;
  if (!f) return null;
  const pitch = 2 * f.partLen;
  return {
    partLen: f.partLen,
    pitch,
    doorStart: Math.ceil(beaconLen / pitch) * pitch,
    doorLen: f.door,
    doorEvery: keyValue(v, 'rach.every_frames') ?? 10,
    beaconLen,
    respStart: SUBSLOTS - pitch,
    clusterMs: keyValue(v, 'beacon.cluster_period_ms') ?? 2000,
    networkMs: keyValue(v, 'beacon.network_period_ms') ?? 4000,
  };
}

export interface Reserved {
  label: string;
  detail: string;
  share: number;
}

/** Shares of the channel, whatever is sent in them. */
export function reserved(p: FramePlan): Reserved[] {
  const every = p.doorEvery * FRAME_MS;
  const beacons =
    p.beaconLen / (SUBSLOTS * (p.clusterMs / FRAME_MS)) +
    p.beaconLen / (SUBSLOTS * (p.networkMs / FRAME_MS));
  return [
    {
      label: 'Random access window',
      detail: `${p.doorLen} subslots every ${every} ms`,
      share: p.doorLen / (SUBSLOTS * p.doorEvery),
    },
    {
      label: 'Answers to random access',
      detail: `${p.pitch} subslots every ${every} ms`,
      share: p.pitch / (SUBSLOTS * p.doorEvery),
    },
    {
      label: 'Beacons',
      detail: `${p.beaconLen} subslots every ${p.clusterMs / 1000} s and ${p.networkMs / 1000} s`,
      share: beacons,
    },
  ];
}

/** A node's own slot: one block every `repetition` frames. */
export function slotShare(p: FramePlan, repetition: number): number {
  return repetition > 0 ? p.pitch / (SUBSLOTS * repetition) : 0;
}

export function total(items: Reserved[]): number {
  return items.reduce((a, r) => a + r.share, 0);
}

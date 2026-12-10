// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// The node's raw readings as the cloud stores them (from encoding.ts).

// ── Adapters: mesh-raw values → friendly internal shape ────────────
//
// OnrpStatusReport carries raw readings (battery_mv, rssi_dbm); the
// cloud stores friendly values (0-100 % battery, 0-4 signal bars).

// Energizer L91 (2× AA Li-FeS2 in series): datasheet L91GL0618, 1 mA
// discharge profile, cell voltage doubled. [pack mV, %], descending.
const L91_PAIR: ReadonlyArray<readonly [number, number]> = [
  [3450, 100],
  [3424, 84],
  [3402, 69],
  [3382, 57],
  [3360, 51],
  [3344, 48],
  [3316, 45],
  [3204, 42],
  [3154, 39],
  [3122, 33],
  [3096, 27],
  [3054, 21],
  [3022, 15],
  [2978, 9],
  [2928, 5],
  [2842, 2],
  [2758, 1],
  [2400, 0],
];

/**
 * Battery level from the Energizer L91 curve in 10 % steps, rounded up (the
 * node-side battery_pct_from_mv, integer arithmetic included). An OpenNR+
 * node with another cell needs its own curve once its status message exists
 * (5.4).
 */
export function batteryPercentFromMv(mv: number): number {
  if (!Number.isFinite(mv)) return 0;
  const v = Math.trunc(mv);
  let pct = 0;
  if (v >= L91_PAIR[0]![0]) {
    pct = 100;
  } else {
    for (let i = 1; i < L91_PAIR.length; i++) {
      const [loMv, loP] = L91_PAIR[i]!;
      if (v < loMv) continue;
      const [hiMv, hiP] = L91_PAIR[i - 1]!;
      const span = hiMv - loMv;
      pct = loP + Math.floor(((v - loMv) * (hiP - loP) + Math.floor(span / 2)) / span);
      break;
    }
  }
  return Math.floor((pct + 9) / 10) * 10;
}

export function signalBarsFromRssi(dbm: number): number {
  // -90 dBm or weaker = 0 bars, -50 dBm or stronger = 4 bars.
  const FLOOR = -90;
  const CEIL = -50;
  if (!Number.isFinite(dbm)) return 0;
  if (dbm <= FLOOR) return 0;
  if (dbm >= CEIL) return 4;
  return Math.round(((dbm - FLOOR) / (CEIL - FLOOR)) * 4);
}

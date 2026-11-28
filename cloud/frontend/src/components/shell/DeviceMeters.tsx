// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// Compact device health readouts: battery bar and 4-level signal pips.

export function BatteryMeter({ level }: { level: number }) {
  const cls = level < 15 ? 'low' : level < 40 ? 'mid' : '';
  return (
    <div className={`battery ${cls}`}>
      <div className="battery-bar">
        <div className="fill" style={{ width: `${level}%` }} />
      </div>
      <span>{level}%</span>
    </div>
  );
}

export function SignalMeter({ level }: { level: number }) {
  return (
    <span className="signal">
      {[1, 2, 3, 4].map((i) => (
        <span key={i} className={i <= level ? 'on' : ''} />
      ))}
    </span>
  );
}

// Signed, so a TX power reads as headroom to the cap.
export function formatDbm(dbm: number): string {
  return `${dbm > 0 ? '+' : ''}${dbm} dBm`;
}

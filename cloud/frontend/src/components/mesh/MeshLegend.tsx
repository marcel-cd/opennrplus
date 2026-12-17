// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/** The links' classes, as MeshLink draws them (lib/uplink.ts marginOf). */
const LIVE = [
  ['strong', 'strong, 20 dB and more'],
  ['good', 'comfortable, 10–20 dB'],
  ['tight', 'tight, 5–10 dB'],
  ['weak', 'weak, under 5 dB'],
  ['unknown', 'not reported'],
] as const;

function Swatch({ cls, label }: { cls: string; label: string }) {
  return (
    <span>
      <svg width="30" height="10" aria-hidden="true">
        <line x1="2" y1="5" x2="28" y2="5" className={`mesh-link ${cls}`} />
      </svg>
      {label}
    </span>
  );
}

export function MeshLegend({ on }: { on: boolean }) {
  return (
    <div className="mesh-legend">
      {on && (
        <>
          <b>Link margin</b>
          {LIVE.map(([cls, label]) => (
            <Swatch key={cls} cls={cls} label={label} />
          ))}
        </>
      )}
      <Swatch cls="assumed" label="parent not known" />
    </div>
  );
}

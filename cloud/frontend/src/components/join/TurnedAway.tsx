// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { ago } from '../../lib/format.js';
import type { Refusal } from '../../lib/join-refusals.js';

/**
 * The attempts the gateways' join servers refused in the last hour, with
 * the reason in plain words (their join logs, doc/architecture.org J3).
 */
export function TurnedAway({
  refused,
  gateways,
  names,
}: {
  refused: Refusal[];
  gateways: Gateway[];
  names: Map<string, string>;
}) {
  if (refused.length === 0) return null;
  return (
    <div className="stack" style={{ gap: 6 }}>
      <h3 className="join-sub">Turned away in the last hour</h3>
      <ul className="join-lines">
        {refused.slice(0, 6).map((r) => {
          const gw = gateways.find((g) => g.code === r.gatewayCode);
          const who = r.eui64 ? (names.get(r.eui64) ?? r.eui64) : 'A node';
          return (
            <li key={`${r.eui64}|${r.gatewayCode}|${r.why}`}>
              <span className={r.eui64 && !names.has(r.eui64) ? 'mono' : undefined}>{who}</span> at{' '}
              {gw ? (gw.name ?? gw.code) : (r.gatewayCode ?? 'a gateway')}: {r.why}{' '}
              <span className="hint">
                · {ago(new Date(r.at))}
                {r.times > 1 ? ` · ${r.times} times` : ''}
              </span>
            </li>
          );
        })}
      </ul>
    </div>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateNode } from '@opennrplus/shared';
import { ago } from '../../lib/format.js';
import { nodeText, type UpdateClock } from '../../lib/update-text.js';
import { Status } from '../ui/Page.js';

/** One line per node: what it runs, where it is in the update, when it was heard. */
export function NodeProgress({
  nodes,
  version,
  clock,
}: {
  nodes: UpdateNode[];
  version: string;
  clock?: UpdateClock;
}) {
  return (
    <div className="table-wrap">
      <table className="t upd-nodes">
        <thead>
          <tr>
            <th>Node</th>
            <th>Runs now</th>
            <th>Status</th>
            <th>Last heard</th>
          </tr>
        </thead>
        <tbody>
          {nodes.map((n) => {
            const s = nodeText(n, version, clock);
            const bar = n.state === 'receiving' && n.percent < 100 && s.tone === 'live';
            return (
              <tr key={n.deviceId}>
                <td>
                  {n.name}
                  {(n.passesOn || (n.notItsFile && n.state !== 'not_in')) && (
                    <span className="sub">router, passes it on to its children</span>
                  )}
                </td>
                <td className="mono">{n.firmware ?? '—'}</td>
                <td>
                  <Status tone={s.tone}>{s.text}</Status>
                  {bar && (
                    <div className="upd-bar small live" title={`${n.percent} %`}>
                      <div style={{ width: `${n.percent}%` }} />
                    </div>
                  )}
                </td>
                <td className="hint">{n.seenAt ? ago(n.seenAt) : '—'}</td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </div>
  );
}

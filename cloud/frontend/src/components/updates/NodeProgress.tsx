// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateNode } from '@opennrplus/shared';
import { ago } from '../../lib/format.js';
import { nodeText } from '../../lib/update-text.js';
import { Status } from '../ui/Page.js';

/** One line per node: what it runs and where it is in the update (plan 7.1c). */
export function NodeProgress({ nodes, version }: { nodes: UpdateNode[]; version: string }) {
  return (
    <div className="table-wrap">
      <table className="t">
        <thead>
          <tr>
            <th>Node</th>
            <th>Runs now</th>
            <th>In this update</th>
            <th style={{ width: '30%' }} />
            <th>Last word</th>
          </tr>
        </thead>
        <tbody>
          {nodes.map((n) => {
            const s = nodeText(n, version);
            return (
              <tr key={n.deviceId}>
                <td>
                  {n.name}
                  {n.passesOn && <span className="sub">another model</span>}
                </td>
                <td className="mono">{n.firmware ?? '—'}</td>
                <td>
                  <Status tone={s.tone}>{s.text}</Status>
                </td>
                <td>
                  {n.state === 'receiving' && s.text !== 'updated' && (
                    <div
                      style={{ height: 6, borderRadius: 3, background: 'var(--border)' }}
                      title={`${n.percent} %`}
                    >
                      <div
                        style={{
                          width: `${n.percent}%`,
                          height: 6,
                          borderRadius: 3,
                          background: 'var(--accent, #2563eb)',
                        }}
                      />
                    </div>
                  )}
                </td>
                <td className="hint">{n.at ? ago(n.at) : '—'}</td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </div>
  );
}

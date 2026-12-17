// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { HW_MODELS, type NodeRegistryEntry } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { useState } from 'react';
import { useDeleteDevice } from '../../hooks/api/devices.js';
import { useRejectClaim } from '../../hooks/api/pending-claims.js';
import { useRegisterNode } from '../../hooks/api/registered-nodes.js';
import { ApiError } from '../../lib/api.js';
import { fmtDateTime, hex32 } from '../../lib/format.js';
import { JOIN_HOW, type NodeView } from '../../lib/nodes.js';
import { useConfirm } from '../ConfirmProvider.js';
import { Card, Hint, Status } from '../ui/Page.js';

/** Register a node's public key beforehand (J2 Known; the lab tool does the same). */
export function RegisterForm() {
  const reg = useRegisterNode();
  const models = HW_MODELS.filter((m) => m.kind === 'node');
  const [f, setF] = useState({ serial: '', eui64: '', key: '', model: models[0]?.code ?? 64 });
  const err =
    reg.error instanceof ApiError ? reg.error.message : reg.error ? 'Not registered.' : null;
  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    reg.mutate(
      {
        serial: f.serial.trim().toUpperCase(),
        eui64: f.eui64.trim().toLowerCase(),
        publicKeyHex: f.key.replace(/\s/g, '').toLowerCase(),
        hwModel: f.model,
      },
      { onSuccess: () => setF({ ...f, serial: '', eui64: '', key: '' }) },
    );
  };
  return (
    <Card
      title="Register a node beforehand"
      hint="It joins without approval whenever joining is open."
    >
      <form className="stack" onSubmit={submit}>
        <div className="form-row">
          <label className="lbl" style={{ flex: '1 1 160px' }}>
            <span>Serial</span>
            <input
              className="field mono"
              required
              placeholder="DNR-…"
              value={f.serial}
              onChange={(e) => setF({ ...f, serial: e.target.value })}
            />
          </label>
          <label className="lbl" style={{ flex: '1 1 200px' }}>
            <span>EUI-64</span>
            <input
              className="field mono"
              required
              placeholder="16 hex digits"
              value={f.eui64}
              onChange={(e) => setF({ ...f, eui64: e.target.value })}
            />
          </label>
          <label className="lbl">
            <span>Model</span>
            <select
              className="field"
              value={f.model}
              onChange={(e) => setF({ ...f, model: Number(e.target.value) })}
            >
              {models.map((m) => (
                <option key={m.code} value={m.code}>
                  {m.description}
                </option>
              ))}
            </select>
          </label>
        </div>
        <label className="lbl">
          <span>Public key (P-256, x and y)</span>
          <textarea
            className="field mono"
            rows={2}
            required
            value={f.key}
            placeholder="128 hex digits, as the node's id pub command prints it"
            onChange={(e) => setF({ ...f, key: e.target.value })}
          />
        </label>
        <div className="form-row" style={{ alignItems: 'center' }}>
          <button type="submit" className="btn primary" disabled={reg.isPending}>
            Register
          </button>
          {err && <span className="error-text">{err}</span>}
          {reg.isSuccess && <Status tone="ok">Registered</Status>}
          <Hint>
            Or from the command line: <span className="mono">tools/lab/onrp_provision.py</span>
          </Hint>
        </div>
      </form>
    </Card>
  );
}

const STATE: Record<NodeRegistryEntry['claimState'], [string, 'ok' | 'warn' | 'err' | 'off']> = {
  committed: ['Joined', 'ok'],
  unclaimed: ['Registered', 'off'],
  pending_admin: ['Waiting for approval', 'warn'],
  blocked: ['Blocked', 'err'],
};

export function RegisteredTable({
  entries,
  nodes,
}: {
  entries: NodeRegistryEntry[];
  nodes: NodeView[];
}) {
  const block = useRejectClaim();
  const remove = useDeleteDevice();
  const confirm = useConfirm();
  const ask = (title: string, message: string, label: string) =>
    confirm({ title, message, confirmLabel: label, danger: true });
  return (
    <Card
      flush
      title="All registered nodes"
      hint="Removing or blocking a joined node changes the network keys for all others (rekey)."
    >
      <div className="table-wrap">
        <table className="t">
          <thead>
            <tr>
              <th>Node</th>
              <th>EUI-64</th>
              <th>How it got in</th>
              <th>Long RD ID</th>
              <th>Status</th>
              <th>Since</th>
              <th />
            </tr>
          </thead>
          <tbody>
            {entries.map((e) => {
              const n = nodes.find((x) => x.reg?.eui64 === e.eui64);
              const [label, tone] = STATE[e.claimState];
              return (
                <tr key={e.eui64}>
                  <td>
                    {n ? (
                      <Link
                        to="/nodes/$nodeId"
                        params={{ nodeId: n.device.id }}
                        style={{ fontWeight: 600 }}
                      >
                        {n.name}
                      </Link>
                    ) : (
                      (e.serial ?? '—')
                    )}
                  </td>
                  <td className="mono">{e.eui64}</td>
                  <td>
                    {e.admittedHow
                      ? JOIN_HOW[e.admittedHow]
                      : e.publicKeyHex
                        ? 'registered beforehand'
                        : '—'}
                  </td>
                  <td className="mono">{hex32(e.longRdId)}</td>
                  <td>
                    <Status tone={tone}>{label}</Status>
                  </td>
                  <td className="hint">{fmtDateTime(e.admittedAt ?? e.createdAt)}</td>
                  <td className="actions">
                    {e.claimState !== 'blocked' && (
                      <button
                        type="button"
                        className="btn small"
                        onClick={() =>
                          void ask(
                            'Block this node?',
                            'Every gateway refuses it from now on.',
                            'Block',
                          ).then(
                            (ok) =>
                              ok &&
                              block.mutate({
                                eui64Hex: e.eui64,
                                reason: 'blocked by the operator',
                              }),
                          )
                        }
                      >
                        Block
                      </button>
                    )}{' '}
                    {n && (
                      <button
                        type="button"
                        className="btn small danger"
                        onClick={() =>
                          void ask(
                            `Remove ${n.name}?`,
                            'It has to join and be approved again; the network keys change.',
                            'Remove',
                          ).then((ok) => ok && remove.mutate(n.device.id))
                        }
                      >
                        Remove
                      </button>
                    )}
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
    </Card>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway, PendingClaim } from '@opennrplus/shared';
import { useApproveClaim, useRejectClaim } from '../../hooks/api/pending-claims.js';
import { ago, groupHex } from '../../lib/format.js';
import { modelName } from '../../lib/nodes.js';
import { useConfirm } from '../ConfirmProvider.js';
import { Hint, Status } from '../ui/Page.js';

/**
 * The nodes that ask to join (J2 Remote): the operator compares the key
 * fingerprint with the one the node shows, then approves or blocks it.
 * An approved node is admitted when it asks again; until its gateway
 * reports the join it shows here as joining.
 */
export function AskingNodes({ asking, gateways }: { asking: PendingClaim[]; gateways: Gateway[] }) {
  const approve = useApproveClaim();
  const block = useRejectClaim();
  const confirm = useConfirm();

  const doBlock = async (eui64Hex: string) => {
    const ok = await confirm({
      title: 'Block this node?',
      message:
        'Every gateway refuses it from now on. A joined node is removed and the network keys change.',
      confirmLabel: 'Block',
      danger: true,
    });
    if (ok) block.mutate({ eui64Hex, reason: 'blocked by the operator' });
  };

  return (
    <>
      {asking.map((p) => {
        const gw = gateways.find((g) => g.code === p.gatewayCode);
        const approving = approve.isPending && approve.variables === p.eui64;
        return (
          <div key={p.eui64} className={`card join-node${p.adminApproved ? ' approved' : ''}`}>
            <div className="what">
              {p.adminApproved ? (
                <Status tone="live">Approved — joining…</Status>
              ) : (
                <span style={{ fontWeight: 600 }}>Asks to join</span>
              )}
              <span>
                EUI-64 <span className="mono">{p.eui64}</span>
              </span>
              <span>
                Key fingerprint{' '}
                <span className="fingerprint">
                  {p.keyFingerprint ? groupHex(p.keyFingerprint) : 'not known'}
                </span>
              </span>
              <Hint>
                {modelName(p.hwModel)} · at {gw ? (gw.name ?? gw.code) : (p.gatewayCode ?? '—')} ·
                asked {ago(p.changedAt)}
              </Hint>
            </div>
            {!p.adminApproved && (
              <div className="acts">
                <button type="button" className="btn danger" onClick={() => void doBlock(p.eui64)}>
                  Block
                </button>
                <button
                  type="button"
                  className="btn primary"
                  disabled={approving}
                  onClick={() => approve.mutate(p.eui64)}
                >
                  {approving ? 'Approving…' : 'Approve'}
                </button>
              </div>
            )}
          </div>
        );
      })}
      {(approve.error || block.error) && (
        <span className="error-text">{(approve.error ?? block.error)?.message}</span>
      )}
    </>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FoundGateway } from '@opennrplus/shared';
import { useNavigate } from '@tanstack/react-router';
import { useState } from 'react';
import { useAddFoundGateway } from '../../hooks/api/gateway-adding.js';
import { useGateways } from '../../hooks/api/gateways.js';
import { ApiError } from '../../lib/api.js';
import { addInput, gatewayLabel, NO_CHOICE } from '../../lib/gateway-adding.js';
import { useConfirm } from '../ConfirmProvider.js';
import { AddGatewayFields } from './AddGatewayFields.js';

/** Add a found gateway; then its page. A replacement is asked about first. */
export function AddFoundForm({
  gateway,
  onCancel,
}: {
  gateway: FoundGateway;
  onCancel: () => void;
}) {
  const [choice, setChoice] = useState(NO_CHOICE);
  const gateways = useGateways().data ?? [];
  const add = useAddFoundGateway();
  const confirm = useConfirm();
  const nav = useNavigate();
  const err = add.error instanceof ApiError ? add.error.message : add.error ? 'Not added.' : null;

  const submit = async (e: React.FormEvent) => {
    e.preventDefault();
    const old = gateways.find((g) => g.id === choice.replacesId);
    if (
      old &&
      !(await confirm({
        title: `Replace ${gatewayLabel(old)}?`,
        message: `The board ${gateway.fingerprint} takes over its record, name and nodes. The old board's certificate is revoked.`,
        confirmLabel: 'Replace',
        danger: true,
      }))
    )
      return;
    // Not a callback of mutate(): the added gateway leaves the found list,
    // this form goes with it, and a gone form's callbacks are not called.
    try {
      const g = await add.mutateAsync({ id: gateway.id, input: addInput(choice) });
      void nav({ to: '/gateways/$gatewayId', params: { gatewayId: g.id } });
    } catch {
      // Shown beside the buttons (add.error).
    }
  };

  return (
    <form className="stack" onSubmit={(e) => void submit(e)}>
      <AddGatewayFields value={choice} onChange={setChoice} gateways={gateways} autoFocus />
      <div className="form-row" style={{ alignItems: 'center' }}>
        <button type="submit" className="btn primary" disabled={add.isPending}>
          Add this gateway
        </button>
        <button type="button" className="btn" onClick={onCancel}>
          Cancel
        </button>
        {err && <span className="error-text">{err}</span>}
      </div>
    </form>
  );
}

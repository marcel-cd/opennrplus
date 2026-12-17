// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { type AddChoice, gatewayLabel } from '../../lib/gateway-adding.js';
import { Hint } from '../ui/Page.js';

/**
 * The optional choices at Add and with a pairing code: a name, a code,
 * or the gateway whose new board this is. A new board keeps that
 * gateway's name and code, so both show what stays and cannot be typed.
 */
export function AddGatewayFields({
  value,
  onChange,
  gateways,
  autoFocus,
}: {
  value: AddChoice;
  onChange: (next: AddChoice) => void;
  gateways: Gateway[];
  autoFocus?: boolean;
}) {
  const old = gateways.find((g) => g.id === value.replacesId);
  return (
    <div className="stack">
      <div className="form-row">
        <label className="lbl" style={{ flex: '1 1 200px' }}>
          <span>Name</span>
          <input
            className="field"
            autoFocus={autoFocus}
            maxLength={120}
            placeholder={old ? '' : 'Optional'}
            disabled={!!old}
            value={old ? (old.name ?? '') : value.name}
            onChange={(e) => onChange({ ...value, name: e.target.value })}
          />
        </label>
        <label className="lbl">
          <span>Code</span>
          <input
            className="field mono"
            placeholder="next free"
            pattern="GW-[0-9A-Za-z]{2,12}"
            title="GW- and 2 to 12 letters or digits, for example GW-07"
            disabled={!!old}
            value={old ? old.code : value.code}
            onChange={(e) => onChange({ ...value, code: e.target.value })}
          />
        </label>
        <label className="lbl">
          <span>It replaces</span>
          <select
            className="field"
            value={value.replacesId}
            onChange={(e) => onChange({ ...value, replacesId: e.target.value })}
          >
            <option value="">— a new gateway —</option>
            {gateways.map((g) => (
              <option key={g.id} value={g.id}>
                {gatewayLabel(g)}
              </option>
            ))}
          </select>
        </label>
      </div>
      <Hint>
        {old
          ? "The new board takes over that gateway's record, name and nodes. The old board's certificate is revoked."
          : 'Without a code it gets the next free one: GW-01, GW-02, …'}
      </Hint>
    </div>
  );
}

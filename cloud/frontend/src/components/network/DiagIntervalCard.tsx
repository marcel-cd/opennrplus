// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { DIAG_INTERVAL_KEY } from '@opennrplus/shared';
import { useState } from 'react';
import { useChangeDiagnostics, useDiagnostics } from '../../hooks/api/diagnostics.js';
import { useNetworkSettings } from '../../hooks/api/network.js';
import { appValue } from '../../lib/airtime.js';
import { ApiError } from '../../lib/api.js';
import { Card } from '../ui/Page.js';

/** The diagnostics interval (plan 6.3b): applies at once, not a network version. */
export function DiagIntervalCard() {
  const d = useDiagnostics().data;
  const file = appValue(useNetworkSettings().data, DIAG_INTERVAL_KEY);
  const change = useChangeDiagnostics();
  const [v, setV] = useState<string>('');
  const shown = v === '' ? String(d?.intervalS ?? '') : v;
  const err = change.error instanceof ApiError ? change.error.message : null;
  return (
    <Card flush title="Diagnostics">
      <div className="setting">
        <div className="what">
          <label htmlFor="diag-iv" style={{ fontWeight: 600 }}>
            A round every {d?.intervalSet != null && <span className="tag changed">set here</span>}
          </label>
          <span className="hint">
            While diagnostics are on, every gateway and node reports this often. Shorter: closer to
            live; longer: less airtime and battery. Applies at once.
          </span>
          <span className="hint">
            10 to 3600; the settings file says {file ?? '—'}.{' '}
            <span className="mono">{DIAG_INTERVAL_KEY}</span>
          </span>
          {err && <span className="error-text">{err}</span>}
        </div>
        <div className="ctl">
          <input
            id="diag-iv"
            className="field"
            type="number"
            min={10}
            max={3600}
            value={shown}
            style={{ width: 110 }}
            onChange={(e) => setV(e.target.value)}
          />
          <span className="hint">s</span>
          <button
            type="button"
            className="btn small"
            disabled={v === '' || change.isPending}
            onClick={() => change.mutate({ intervalS: Number(v) }, { onSuccess: () => setV('') })}
          >
            Save
          </button>
          {d?.intervalSet != null && (
            <button
              type="button"
              className="btn small"
              onClick={() => change.mutate({ intervalS: null })}
            >
              Reset
            </button>
          )}
        </div>
      </div>
    </Card>
  );
}

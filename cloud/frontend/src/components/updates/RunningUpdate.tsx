// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage, UpdateStatus } from '@opennrplus/shared';
import { useInstallUpdate, useStopUpdate } from '../../hooks/api/firmware.js';
import { useNow } from '../../hooks/useNow.js';
import { ago } from '../../lib/format.js';
import { updateFlow } from '../../lib/update-flow.js';
import { modelName } from '../../lib/update-text.js';
import { useConfirm } from '../ConfirmProvider.js';
import { Card, Status } from '../ui/Page.js';
import { NodeProgress } from './NodeProgress.js';
import { UpdateSteps } from './UpdateSteps.js';

/**
 * An update that runs (plan 7.1c): its steps, where the current one stands
 * with its one action, then every node. Step 1 every node gets the file,
 * step 2 all install it together — only then, so no router restarts while
 * its children still fetch the file from it.
 */
export function RunningUpdate({ st, file }: { st: UpdateStatus; file: FirmwareImage }) {
  const install = useInstallUpdate();
  const stop = useStopUpdate();
  const confirm = useConfirm();
  const now = useNow(1000);
  const f = updateFlow(st, file, now);
  const since = st.since ? new Date(st.since) : null;
  const busy = install.isPending || stop.isPending;
  // An install refused earlier says nothing once the stage moved on.
  const error =
    (f.stage === 'ready' || f.stage === 'bringing' ? install.error : null) ?? stop.error;

  return (
    <Card
      title={`Update to ${file.version}`}
      hint={`${modelName(file.hwModel)} · ${st.step === 'installing' ? 'install sent' : 'started'} ${ago(st.since)}`}
    >
      <UpdateSteps step={f.step} />
      <div className="upd-now">
        <Status tone={f.summary.tone}>{f.summary.text}</Status>
        <div className={`upd-bar ${f.summary.tone}`}>
          <div style={{ width: `${f.percent}%` }} />
        </div>
        {!f.attention && <p className="hint">{f.hint}</p>}
        {f.attention && (
          <div className={`upd-attention ${f.attention.tone}`} role="alert">
            <b>{f.attention.title}</b>
            <p>{f.attention.text}</p>
            {f.attention.install && (
              <div className="form-row">
                <button
                  type="button"
                  className="btn"
                  disabled={busy}
                  onClick={async () => {
                    const ok = await confirm({
                      title: `${f.attention?.install?.label}?`,
                      message: f.attention?.install?.note,
                      confirmLabel: 'Install now',
                    });
                    if (ok) install.mutate(true);
                  }}
                >
                  {f.attention.install.label}
                </button>
                <span className="hint">{f.attention.install.note}</span>
              </div>
            )}
          </div>
        )}
        {/* The stage's action and stopping, side by side. */}
        <div className="form-row">
          {f.action && (
            <button
              type="button"
              className="btn primary"
              disabled={busy}
              onClick={() =>
                f.action?.kind === 'install' ? install.mutate(false) : stop.mutate(undefined)
              }
            >
              {f.action.label}
            </button>
          )}
          {f.stage !== 'done' && (
            <button
              type="button"
              className="btn"
              disabled={busy}
              onClick={async () => {
                const ok = await confirm({
                  title: 'Stop the update?',
                  message: 'Nodes that have not installed it keep their current firmware.',
                  confirmLabel: 'Stop the update',
                  danger: true,
                });
                if (ok) stop.mutate(undefined);
              }}
            >
              Stop the update
            </button>
          )}
        </div>
        {error && <p className="error-text">{error.message}</p>}
      </div>
      <NodeProgress nodes={st.nodes} version={file.version} clock={{ step: st.step, since, now }} />
    </Card>
  );
}

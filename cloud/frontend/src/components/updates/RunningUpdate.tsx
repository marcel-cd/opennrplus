// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage, UpdateStatus } from '@opennrplus/shared';
import { useInstallUpdate, useStopUpdate } from '../../hooks/api/firmware.js';
import { ago } from '../../lib/format.js';
import { modelName } from '../../lib/update-text.js';
import { Card, Status } from '../ui/Page.js';
import { NodeProgress } from './NodeProgress.js';

/**
 * An update that runs (plan 7.1c): step 1, every node gets the file;
 * step 2, all install it together — only then, so no router restarts
 * while its children still fetch the file from it.
 */
export function RunningUpdate({ st, file }: { st: UpdateStatus; file: FirmwareImage }) {
  const install = useInstallUpdate();
  const stop = useStopUpdate();
  const targets = st.nodes.filter((n) => !n.passesOn);
  const updated = targets.filter((n) => n.firmware === file.version).length;
  // The nodes that do not run it: those the update is for.
  const todo = targets.filter((n) => n.firmware !== file.version);
  const have = todo.filter((n) => n.state === 'has_file').length;
  const missing = todo.filter((n) => n.state !== 'has_file');
  const failed = todo.filter((n) => n.state === 'failed');
  const gwHas = st.gateways.filter((g) => g.stored && g.imageId === file.imageId).length;
  const bringing = st.step === 'bringing' && todo.length > 0;
  const done = updated === targets.length;
  const already = updated > 0 && !done ? ` ${updated} run it already.` : '';
  // An install refused earlier says nothing once every node runs it.
  const error = (done ? null : install.error) ?? stop.error;

  return (
    <Card
      title={`Update to ${file.version}`}
      hint={`For the nodes of the model ${modelName(file.hwModel)}: ${targets.length} in the network.${already} Started ${ago(st.since)}.`}
    >
      {done ? (
        <p>
          <Status tone="ok">
            Every node of this model runs {file.version}: nothing left to do.
          </Status>
        </p>
      ) : (
        <ol className="steps" style={{ paddingLeft: 18, display: 'grid', gap: 14 }}>
          <li>
            <b>Bring the firmware to every node</b>{' '}
            {bringing ? (
              <Status tone={have === todo.length ? 'ok' : 'live'}>
                {have} of {todo.length} have it
              </Status>
            ) : (
              <Status tone="ok">done</Status>
            )}
            <p className="hint">
              {gwHas
                ? `${gwHas} of ${st.gateways.length} gateway(s) keep the file and give it to their nodes; routers pass it on to theirs. The nodes keep running their old firmware meanwhile.`
                : 'The file is on its way to the gateways…'}
            </p>
          </li>
          <li>
            <b>Install it on all nodes together</b>{' '}
            {st.step === 'installing' && (
              <Status tone={done ? 'ok' : 'live'}>
                {updated} of {targets.length} run {file.version}
              </Status>
            )}
            {bringing && (
              <>
                <p className="hint">
                  {missing.length === 0
                    ? 'Every node that needs it has it: they install it and restart. A node that does not come back with it goes back to its old firmware by itself.'
                    : `Possible once every node has it. Still missing: ${missing.map((n) => n.name).join(', ')}.`}
                </p>
                <div className="form-row">
                  <button
                    type="button"
                    className="btn primary"
                    disabled={missing.length > 0 || install.isPending}
                    onClick={() => install.mutate(false)}
                  >
                    Install on {todo.length} node(s)
                  </button>
                  {missing.length > 0 && have > 0 && (
                    <button
                      type="button"
                      className="btn"
                      disabled={install.isPending}
                      onClick={() => {
                        if (
                          window.confirm(
                            `Install on the ${have} node(s) that have it? ${missing.length} node(s) stay on their old firmware.`,
                          )
                        )
                          install.mutate(true);
                      }}
                    >
                      Install on the {have} that have it
                    </button>
                  )}
                </div>
              </>
            )}
          </li>
        </ol>
      )}
      {failed.length > 0 && (
        <p className="error-text">{failed.length} node(s) could not take the update: see below.</p>
      )}
      <NodeProgress nodes={st.nodes} version={file.version} />
      <div className="form-row" style={{ marginTop: 12 }}>
        <button
          type="button"
          className="btn"
          disabled={stop.isPending}
          onClick={() => {
            if (
              done ||
              window.confirm('Stop the update? Nodes that did not install it keep their firmware.')
            )
              stop.mutate(undefined);
          }}
        >
          {done ? 'Finish' : 'Stop the update'}
        </button>
      </div>
      {error && <p className="error-text">{error.message}</p>}
    </Card>
  );
}

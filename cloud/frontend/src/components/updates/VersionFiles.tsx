// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage } from '@opennrplus/shared';
import { ago, plural } from '../../lib/format.js';
import { modelName } from '../../lib/update-text.js';
import type { UpdateVersion, VersionFile } from '../../lib/update-versions.js';
import { useConfirm } from '../ConfirmProvider.js';
import { Status } from '../ui/Page.js';
import { StopInEffect } from './StopInEffect.js';

/* What an update with this file would do for the nodes of its model. */
function fileText(x: VersionFile): string {
  if (x.replaced) return 'not used: a newer upload of this version is';
  if (x.nodes === 0) return 'no node of this model';
  if (x.todo === 0) return x.nodes === 1 ? 'the node runs it' : `all ${x.nodes} nodes run it`;
  return x.todo === x.nodes
    ? `${plural(x.todo, 'node')} to update`
    : `${x.todo} of ${x.nodes} nodes to update`;
}

/* What the operator agrees to: the order of the models, and who is left out. */
function startMessage(v: UpdateVersion): string {
  const models = v.start.map((f) => modelName(f.hwModel));
  const how =
    models.length === 1
      ? `The ${models[0]} nodes download it first and keep running meanwhile; then you install it on all of them together.`
      : `One model after the other: ${models.join(', then ')}. The nodes download the firmware and keep running meanwhile. You install it once; the models that follow install by themselves.`;
  const left = v.missing.map((m) => modelName(m.hwModel));
  return left.length === 0
    ? how
    : `${how} There is no firmware ${v.version} for ${left.join(' and ')}: those nodes keep what they run.`;
}

/**
 * One firmware version: its file for each hardware model, the
 * models in the network that have none, and the one button that updates
 * every model it has a file for.
 */
export function VersionFiles({
  v,
  busy,
  needed,
  onStart,
  onDelete,
}: {
  v: UpdateVersion;
  busy: boolean;
  /** Whether the update in effect needs the file: it is stopped, not deleted. */
  needed: (file: FirmwareImage) => boolean;
  onStart: (files: FirmwareImage[]) => void;
  onDelete: (file: FirmwareImage) => void;
}) {
  const confirm = useConfirm();
  return (
    <tbody>
      <tr className="upd-version">
        <td colSpan={3}>
          <b className="mono">{v.version}</b>
        </td>
        <td className="actions">
          {v.todo > 0 ? (
            <button
              type="button"
              className="btn primary small"
              disabled={busy}
              onClick={async () => {
                const ok = await confirm({
                  title: `Update ${plural(v.todo, 'node')} to ${v.version}?`,
                  message: startMessage(v),
                  confirmLabel: 'Start the update',
                });
                if (ok) onStart(v.start);
              }}
            >
              Update {plural(v.todo, 'node')}
            </button>
          ) : (
            <span className="hint">no node to update</span>
          )}
        </td>
      </tr>
      {v.files.map((x) => (
        <tr key={x.file.id} className={x.todo > 0 && !x.replaced ? undefined : 'muted'}>
          <td>
            {modelName(x.file.hwModel)}
            {x.file.note && <span className="sub">{x.file.note}</span>}
          </td>
          <td>{fileText(x)}</td>
          <td className="hint">{ago(x.file.uploadedAt)}</td>
          <td className="actions">
            {needed(x.file) ? (
              <>
                <span className="hint" title="Stop the update, then the file can be deleted">
                  in effect
                </span>{' '}
                <StopInEffect version={v.version} small />
              </>
            ) : (
              <button
                type="button"
                className="btn small"
                disabled={busy}
                onClick={async () => {
                  const ok = await confirm({
                    title: `Delete the firmware ${v.version}?`,
                    message: `For ${modelName(x.file.hwModel)}. You can add it again from the build.`,
                    confirmLabel: 'Delete',
                    danger: true,
                  });
                  if (ok) onDelete(x.file);
                }}
              >
                Delete
              </button>
            )}
          </td>
        </tr>
      ))}
      {v.missing.map((m) => (
        <tr key={m.hwModel}>
          <td>{modelName(m.hwModel)}</td>
          <td colSpan={3}>
            <Status tone="warn">
              {`No firmware ${v.version} for this model: ${m.nodes === 1 ? 'its node keeps what it runs' : `its ${m.nodes} nodes keep what they run`}.`}
            </Status>
          </td>
        </tr>
      ))}
    </tbody>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Device, FirmwareImage } from '@opennrplus/shared';
import { useRef } from 'react';
import { useDeleteFirmware, useStartUpdate, useUploadFirmware } from '../../hooks/api/firmware.js';
import { ago, plural } from '../../lib/format.js';
import { modelName } from '../../lib/update-text.js';
import { useConfirm } from '../ConfirmProvider.js';
import { Card } from '../ui/Page.js';

/**
 * Starting an update (plan 7.1c): each firmware says how many nodes of its
 * model it would update and starts that update with one click. New
 * firmware comes from the build's zephyr.ota (`make ota`).
 */
export function StartUpdate({ files, devices }: { files: FirmwareImage[]; devices: Device[] }) {
  const upload = useUploadFirmware();
  const remove = useDeleteFirmware();
  const start = useStartUpdate();
  const confirm = useConfirm();
  const pick = useRef<HTMLInputElement>(null);
  const of = (f: FirmwareImage) => devices.filter((d) => d.hwModel === f.hwModel);
  // The nodes of its model that do not run it: those it would update.
  const todo = (f: FirmwareImage) => of(f).filter((d) => d.firmware !== f.version).length;

  return (
    <Card
      title="Start an update"
      hint="Every node of the firmware's model gets it first while it keeps running; then you install it on all of them together."
      aside={
        <>
          <input
            ref={pick}
            type="file"
            accept=".ota"
            hidden
            onChange={(e) => {
              const f = e.target.files?.[0];
              e.target.value = ''; // the same file again is a change too
              if (f) upload.mutate({ file: f, note: '' });
            }}
          />
          <button
            type="button"
            className="btn"
            disabled={upload.isPending}
            onClick={() => pick.current?.click()}
          >
            {upload.isPending ? 'Adding…' : 'Add firmware…'}
          </button>
        </>
      }
    >
      {files.length === 0 ? (
        <p className="hint">No firmware yet: add the build's zephyr.ota (make ota).</p>
      ) : (
        <div className="table-wrap">
          <table className="t upd-files">
            <thead>
              <tr>
                <th>Firmware</th>
                <th>For</th>
                <th>Added</th>
                <th />
                <th />
              </tr>
            </thead>
            <tbody>
              {files.map((f) => {
                const n = of(f).length;
                const k = todo(f);
                return (
                  <tr key={f.id} className={k > 0 ? undefined : 'muted'}>
                    <td>
                      <b className="mono">{f.version}</b>
                      {f.note && <span className="sub">{f.note}</span>}
                    </td>
                    <td>{modelName(f.hwModel)}</td>
                    <td className="hint">{ago(f.uploadedAt)}</td>
                    <td>
                      {k > 0 ? (
                        <button
                          type="button"
                          className="btn primary small"
                          disabled={start.isPending}
                          onClick={async () => {
                            const ok = await confirm({
                              title: `Update ${plural(k, 'node')} to ${f.version}?`,
                              message: `The ${modelName(f.hwModel)} nodes download it first and keep running meanwhile; then you install it on all of them together.`,
                              confirmLabel: 'Start the update',
                            });
                            if (ok) start.mutate(f.id);
                          }}
                        >
                          Update {plural(k, 'node')}
                        </button>
                      ) : (
                        <span className="hint">
                          {n === 0
                            ? 'no node of this model'
                            : n === 1
                              ? 'the node runs it'
                              : `all ${n} nodes run it`}
                        </span>
                      )}
                    </td>
                    <td>
                      <button
                        type="button"
                        className="btn small"
                        disabled={remove.isPending}
                        onClick={async () => {
                          const ok = await confirm({
                            title: `Delete the firmware ${f.version}?`,
                            message: `For ${modelName(f.hwModel)}. You can add it again from the build.`,
                            confirmLabel: 'Delete',
                            danger: true,
                          });
                          if (ok) remove.mutate(f.id);
                        }}
                      >
                        Delete
                      </button>
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        </div>
      )}
      {start.error && <p className="error-text">{start.error.message}</p>}
      {upload.error && <p className="error-text">{upload.error.message}</p>}
    </Card>
  );
}

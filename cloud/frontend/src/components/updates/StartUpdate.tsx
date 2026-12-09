// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Device, FirmwareImage } from '@opennrplus/shared';
import { useRef, useState } from 'react';
import { useDeleteFirmware, useStartUpdate, useUploadFirmware } from '../../hooks/api/firmware.js';
import { ago, plural } from '../../lib/format.js';
import { modelName } from '../../lib/update-text.js';
import { Card } from '../ui/Page.js';

/**
 * Starting an update (plan 7.1c): each firmware says what it would do —
 * how many nodes of its model it updates; one is chosen and started. New
 * firmware comes from the build's zephyr.ota (`make ota`).
 */
export function StartUpdate({ files, devices }: { files: FirmwareImage[]; devices: Device[] }) {
  const upload = useUploadFirmware();
  const remove = useDeleteFirmware();
  const start = useStartUpdate();
  const [picked, setPicked] = useState('');
  const pick = useRef<HTMLInputElement>(null);
  const of = (f: FirmwareImage) => devices.filter((d) => d.hwModel === f.hwModel);
  // The nodes of its model that do not run it: those it would update.
  const todo = (f: FirmwareImage) => of(f).filter((d) => d.firmware !== f.version).length;
  const chosen = files.find((f) => f.id === picked && todo(f) > 0) ?? null;

  return (
    <Card
      title="Start an update"
      hint="Choose the firmware. Every node of its model gets it first while it keeps running; then you install it on all of them together."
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
              if (f) {
                upload
                  .mutateAsync({ file: f, note: '' })
                  .then((added) => setPicked(added.id))
                  .catch(() => undefined); // shown below
              }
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
                <th />
                <th>Firmware</th>
                <th>For</th>
                <th>Would update</th>
                <th>Added</th>
                <th />
              </tr>
            </thead>
            <tbody>
              {files.map((f) => {
                const n = of(f).length;
                const k = todo(f);
                const can = k > 0;
                return (
                  <tr
                    key={f.id}
                    className={can ? undefined : 'muted'}
                    onClick={() => can && setPicked(f.id)}
                    style={{ cursor: can ? 'pointer' : 'default' }}
                  >
                    <td>
                      <input
                        type="radio"
                        name="firmware"
                        disabled={!can}
                        checked={chosen?.id === f.id}
                        onChange={() => setPicked(f.id)}
                        aria-label={`${modelName(f.hwModel)} ${f.version}`}
                      />
                    </td>
                    <td>
                      <b className="mono">{f.version}</b>
                      {f.note && <span className="sub">{f.note}</span>}
                    </td>
                    <td>{modelName(f.hwModel)}</td>
                    <td>
                      {n === 0
                        ? 'no node of this model'
                        : can
                          ? `${plural(k, 'node')} of ${n}`
                          : `none: ${n === 1 ? 'it runs' : `all ${n} run`} it`}
                    </td>
                    <td className="hint">{ago(f.uploadedAt)}</td>
                    <td>
                      <button
                        type="button"
                        className="btn small"
                        disabled={remove.isPending}
                        onClick={(e) => {
                          e.stopPropagation();
                          if (window.confirm(`Delete the firmware ${f.version}?`))
                            remove.mutate(f.id);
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
      <div className="form-row" style={{ marginTop: 14 }}>
        <button
          type="button"
          className="btn primary"
          disabled={!chosen || start.isPending}
          onClick={() => chosen && start.mutate(chosen.id)}
        >
          {chosen
            ? `Update ${plural(todo(chosen), 'node')} to ${chosen.version}`
            : 'Start the update'}
        </button>
        {!chosen && <span className="hint">Choose a firmware above.</span>}
      </div>
      {start.error && <p className="error-text">{start.error.message}</p>}
      {upload.error && <p className="error-text">{upload.error.message}</p>}
    </Card>
  );
}

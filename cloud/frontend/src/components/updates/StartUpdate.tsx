// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Device, FirmwareImage } from '@opennrplus/shared';
import { useRef, useState } from 'react';
import { useDeleteFirmware, useStartUpdate, useUploadFirmware } from '../../hooks/api/firmware.js';
import { ago } from '../../lib/format.js';
import { modelName } from '../../lib/update-text.js';
import { Card } from '../ui/Page.js';

/**
 * Starting an update (plan 7.1c): pick a firmware file — or add one, the
 * build's zephyr.ota (`make ota`) — and bring it to the nodes of its model.
 */
export function StartUpdate({ files, devices }: { files: FirmwareImage[]; devices: Device[] }) {
  const upload = useUploadFirmware();
  const remove = useDeleteFirmware();
  const start = useStartUpdate();
  const [picked, setPicked] = useState('');
  const pick = useRef<HTMLInputElement>(null);
  const chosen = files.find((f) => f.id === picked) ?? null;
  const of = (f: FirmwareImage) => devices.filter((d) => d.hwModel === f.hwModel);
  // Every node of its model runs it: nothing to update.
  const allOn = (f: FirmwareImage) => of(f).every((d) => d.firmware === f.version);

  return (
    <Card
      title="Start an update"
      hint="1. Choose the new firmware. 2. Bring it to the nodes. 3. Once all have it, install it on all of them together."
    >
      {files.length === 0 ? (
        <p className="hint">No firmware files yet: add one below.</p>
      ) : (
        <div className="table-wrap">
          <table className="t">
            <thead>
              <tr>
                <th />
                <th>Firmware</th>
                <th>For</th>
                <th>Nodes</th>
                <th>Added</th>
                <th />
              </tr>
            </thead>
            <tbody>
              {files.map((f) => {
                const nodes = of(f);
                const on = nodes.filter((d) => d.firmware === f.version).length;
                return (
                  <tr key={f.id} onClick={() => setPicked(f.id)} style={{ cursor: 'pointer' }}>
                    <td>
                      <input
                        type="radio"
                        name="firmware"
                        checked={picked === f.id}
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
                      {nodes.length === 0
                        ? 'none in the network'
                        : on === nodes.length
                          ? `${nodes.length}, all run it`
                          : `${nodes.length} (${on} already on it)`}
                    </td>
                    <td className="hint">{ago(f.uploadedAt)}</td>
                    <td>
                      <button
                        type="button"
                        className="btn"
                        disabled={remove.isPending}
                        onClick={(e) => {
                          e.stopPropagation();
                          if (window.confirm(`Delete the firmware file ${f.version}?`))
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
      <div className="form-row" style={{ marginTop: 12 }}>
        <button
          type="button"
          className="btn primary"
          disabled={!chosen || of(chosen).length === 0 || allOn(chosen) || start.isPending}
          onClick={() => chosen && start.mutate(chosen.id)}
        >
          {!chosen
            ? 'Choose a firmware above'
            : of(chosen).length === 0
              ? `No node of this model in the network`
              : allOn(chosen)
                ? `Every node of this model runs ${chosen.version} already`
                : `Bring ${chosen.version} to the ${of(chosen).filter((d) => d.firmware !== chosen.version).length} node(s) that do not run it`}
        </button>
      </div>
      {start.error && <p className="error-text">{start.error.message}</p>}
      <div className="form-row" style={{ marginTop: 18, alignItems: 'center' }}>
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
          {upload.isPending ? 'Adding…' : 'Add a firmware file…'}
        </button>
        <span className="hint">The build's zephyr.ota (make ota).</span>
      </div>
      {upload.error && <p className="error-text">{upload.error.message}</p>}
    </Card>
  );
}

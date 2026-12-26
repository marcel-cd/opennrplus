// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device, FirmwareImage, UpdateStatus } from '@opennrplus/shared';
import { useRef } from 'react';
import { useDeleteFirmware, useStartUpdate, useUploadFirmware } from '../../hooks/api/firmware.js';
import { neededByUpdate } from '../../lib/update-needed.js';
import { updateVersions } from '../../lib/update-versions.js';
import { Card } from '../ui/Page.js';
import { VersionFiles } from './VersionFiles.js';

/**
 * Starting an update: each firmware version shows its file for
 * each hardware model and starts the update of all of them with one click.
 * New firmware comes from the build's zephyr.ota (`make ota`), one file
 * per hardware model.
 */
export function StartUpdate({
  files,
  devices,
  st,
}: {
  files: FirmwareImage[];
  devices: Device[];
  /** Where the update stands: a file it needs is not deleted. */
  st: UpdateStatus | undefined;
}) {
  const upload = useUploadFirmware();
  const remove = useDeleteFirmware();
  const start = useStartUpdate();
  const pick = useRef<HTMLInputElement>(null);
  const versions = updateVersions(files, devices);
  const busy = start.isPending || remove.isPending;

  return (
    <Card
      title="Start an update"
      hint="Every node gets the firmware for its model first while it keeps running; then you install it on all of them together. Several models are updated one after the other."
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
        <p className="hint">
          No firmware yet: add the build's zephyr.ota (make ota), one for each hardware model.
        </p>
      ) : (
        <div className="table-wrap">
          <table className="t upd-files">
            <thead>
              <tr>
                <th>Firmware</th>
                <th>Nodes</th>
                <th>Added</th>
                <th />
              </tr>
            </thead>
            {versions.map((v) => (
              <VersionFiles
                key={v.version}
                v={v}
                busy={busy}
                needed={(f) => neededByUpdate(st, f.id)}
                onStart={(fs) => start.mutate(fs.map((f) => f.id))}
                onDelete={(f) => remove.mutate(f.id)}
              />
            ))}
          </table>
        </div>
      )}
      {remove.error && <p className="error-text">{remove.error.message}</p>}
      {start.error && <p className="error-text">{start.error.message}</p>}
      {upload.error && <p className="error-text">{upload.error.message}</p>}
    </Card>
  );
}

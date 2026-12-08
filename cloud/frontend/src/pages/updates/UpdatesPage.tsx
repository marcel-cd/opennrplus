// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { HW_MODELS_BY_CODE } from '@opennrplus/shared';
import { useState } from 'react';
import { Card, Empty, Page } from '../../components/ui/Page.js';
import { useDevices } from '../../hooks/api/devices.js';
import {
  useDeleteFirmware,
  useFirmwareImages,
  useUploadFirmware,
} from '../../hooks/api/firmware.js';
import { ago } from '../../lib/format.js';

const short = (hex: string | null) => (hex ? `${hex.slice(0, 8)}…` : '—');

/** Node firmware over the mesh (plan 7.1d, doc/node/update.org): the images. */
export function UpdatesPage() {
  const images = useFirmwareImages();
  const devices = useDevices().data ?? [];
  const upload = useUploadFirmware();
  const remove = useDeleteFirmware();
  const [file, setFile] = useState<File | null>(null);
  const [note, setNote] = useState('');
  const rows = images.data ?? [];

  return (
    <Page
      title="Updates"
      sub="New firmware for the nodes, brought over the mesh hop by hop (TS 103 874-4). Upload the update file of the node firmware's build (zephyr.ota): the signed image, compressed and encrypted for your product's nodes. It names the hardware model it is for and its version; only nodes of that model take it into use."
    >
      <Card title="Upload an update file">
        <form
          className="form-row"
          onSubmit={(e) => {
            e.preventDefault();
            if (file) void upload.mutateAsync({ file, note }).then(() => setNote(''));
          }}
        >
          <label className="lbl" style={{ flex: '1 1 260px' }}>
            <span>File</span>
            <input
              className="field"
              type="file"
              accept=".ota"
              onChange={(e) => setFile(e.target.files?.[0] ?? null)}
            />
          </label>
          <label className="lbl" style={{ flex: '2 1 260px' }}>
            <span>Note</span>
            <input
              className="field"
              placeholder="What changed (optional)"
              maxLength={200}
              value={note}
              onChange={(e) => setNote(e.target.value)}
            />
          </label>
          <button type="submit" className="btn primary" disabled={!file || upload.isPending}>
            {upload.isPending ? 'Uploading…' : 'Upload'}
          </button>
        </form>
        {upload.error && <p className="error-text">{upload.error.message}</p>}
      </Card>
      <Card title="Update files" flush>
        {rows.length === 0 ? (
          <Empty title={images.isLoading ? 'Loading…' : 'No update files yet'}>
            <p className="hint">Build the node firmware and upload its zephyr.ota.</p>
          </Empty>
        ) : (
          <div className="table-wrap">
            <table className="t">
              <thead>
                <tr>
                  <th>For</th>
                  <th>Version</th>
                  <th>Nodes on it</th>
                  <th>Size</th>
                  <th>Image ID</th>
                  <th>Product</th>
                  <th>Uploaded</th>
                  <th />
                </tr>
              </thead>
              <tbody>
                {rows.map((i) => {
                  const model = devices.filter((d) => d.hwModel === i.hwModel);
                  const on = model.filter((d) => d.firmware === i.version).length;
                  return (
                    <tr key={i.id}>
                      <td>
                        {HW_MODELS_BY_CODE[i.hwModel]?.description ?? `model ${i.hwModel}`}
                        {i.note && <span className="sub">{i.note}</span>}
                      </td>
                      <td className="mono">{i.version}</td>
                      <td>{`${on} of ${model.length}`}</td>
                      <td>{`${Math.round(i.size / 1024)} KB`}</td>
                      <td className="mono" title={`image hash ${i.imageHash}`}>
                        {`0x${i.imageId.toString(16).padStart(4, '0')}`}
                      </td>
                      <td className="mono" title={i.vendor}>
                        {short(i.vendor)}
                      </td>
                      <td className="hint">{ago(i.uploadedAt)}</td>
                      <td>
                        <button
                          type="button"
                          className="btn"
                          disabled={remove.isPending}
                          onClick={() => {
                            if (window.confirm(`Delete update file ${i.version}?`))
                              remove.mutate(i.id);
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
        <div className="foot hint">
          Image ID: the standard's ID of the file (its CRC-16); the image hash shows on hover.
          Product: the vendor ID in the file, your product's UUID. Size: the file; the image
          unpacked is larger.
        </div>
      </Card>
    </Page>
  );
}

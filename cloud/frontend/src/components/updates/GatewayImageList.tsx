// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type GatewayImage, HW_MODELS_BY_KIND } from '@opennrplus/shared';
import { ago } from '../../lib/format.js';
import { useConfirm } from '../ConfirmProvider.js';

const kB = (n: number) => `${Math.round(n / 1024).toLocaleString('en-GB')} kB`;

/** The gateway models on the image's chip, by name. */
const boards = (chip: string) =>
  HW_MODELS_BY_KIND.gateway
    .filter((m) => m.chip === chip)
    .map((m) => m.slug)
    .join(', ');

/** The gateway images uploaded: the one chosen is what "Update to" sends. */
export function GatewayImageList({
  images,
  chosen,
  busy,
  onChoose,
  onDelete,
}: {
  images: GatewayImage[];
  chosen: string | undefined;
  busy: boolean;
  onChoose: (id: string) => void;
  onDelete: (image: GatewayImage) => void;
}) {
  const confirm = useConfirm();
  return (
    <div className="table-wrap">
      <table className="t">
        <thead>
          <tr>
            <th>Image</th>
            <th>For</th>
            <th>Size</th>
            <th>Added</th>
            <th />
          </tr>
        </thead>
        <tbody>
          {images.map((im) => (
            <tr key={im.id}>
              <td>
                <label>
                  <input
                    type="radio"
                    name="gateway-image"
                    checked={chosen === im.id}
                    onChange={() => onChoose(im.id)}
                  />{' '}
                  <b className="mono">{im.version}</b>
                </label>
                <span className="sub mono">sha256 {im.sha256.slice(0, 16)}…</span>
              </td>
              <td>
                {im.chip}
                <span className="sub">{boards(im.chip)}</span>
              </td>
              <td>{kB(im.size)}</td>
              <td className="hint">{ago(im.uploadedAt)}</td>
              <td className="actions">
                <button
                  type="button"
                  className="btn small"
                  disabled={busy}
                  onClick={async () => {
                    const ok = await confirm({
                      title: `Delete the gateway image ${im.version}?`,
                      message: 'Gateways that run it keep it. You can add it again from the build.',
                      confirmLabel: 'Delete',
                      danger: true,
                    });
                    if (ok) onDelete(im);
                  }}
                >
                  Delete
                </button>
              </td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

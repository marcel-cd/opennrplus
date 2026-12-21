// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type Gateway, type GatewayImage, gatewayImageMismatch } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { ago } from '../../lib/format.js';
import { gatewayUpdateText, updateUnderWay } from '../../lib/gateway-update-text.js';
import { gatewayName, gatewayOnline } from '../../lib/nodes.js';
import { useConfirm } from '../ConfirmProvider.js';
import { Status } from '../ui/Page.js';

/** A gateway's last update in plain words, with when; a dash when none yet. */
export function GatewayUpdateState({ g }: { g: Gateway }) {
  const t = gatewayUpdateText(g.update);
  if (!t || !g.update) return <span className="hint">no update yet</span>;
  return (
    <>
      <Status tone={t.tone}>{t.text}</Status> <span className="hint">{ago(g.update.at)}</span>
    </>
  );
}

/**
 * Each gateway: what its host and radio run (from its status), its last
 * update, and the button that sends it the chosen image.
 */
export function GatewayUpdateRows({
  gateways,
  image,
  busy,
  onUpdate,
}: {
  gateways: Gateway[];
  image: GatewayImage | undefined;
  busy: boolean;
  onUpdate: (g: Gateway, image: GatewayImage) => void;
}) {
  const confirm = useConfirm();
  const action = (g: Gateway) => {
    if (!image) return <span className="hint">add an image first</span>;
    const misfit = gatewayImageMismatch(image.chip, g.reportedHwModel || g.hwModel);
    if (misfit) {
      return (
        <span className="hint" title={misfit}>
          not this image: it is for {image.chip}
        </span>
      );
    }
    if (!gatewayOnline(g)) return <span className="hint">offline</span>;
    if (updateUnderWay(g.update)) return <span className="hint">wait for its update</span>;
    const same = g.firmware === image.version;
    return (
      <button
        type="button"
        className={`btn small${same ? '' : ' primary'}`}
        disabled={busy}
        onClick={async () => {
          const ok = await confirm({
            title: `Update ${gatewayName(g)} to ${image.version}?`,
            message: `${same ? 'It runs this version already; it gets it again. ' : ''}The gateway takes the image while it keeps running, then restarts into it; its nodes reach the cloud again once it is back. It tries the new image for up to 10 minutes and keeps it once its radio and this cloud are reached; else it goes back to ${g.firmware ?? 'the image it runs now'} by itself.`,
            confirmLabel: 'Update',
          });
          if (ok) onUpdate(g, image);
        }}
      >
        {same ? `Install ${image.version} again` : `Update to ${image.version}`}
      </button>
    );
  };
  return (
    <div className="table-wrap">
      <table className="t">
        <thead>
          <tr>
            <th>Gateway</th>
            <th>Host runs</th>
            <th>Radio runs</th>
            <th>Last update</th>
            <th />
          </tr>
        </thead>
        <tbody>
          {gateways.map((g) => (
            <tr key={g.id}>
              <td>
                <Link to="/gateways/$gatewayId" params={{ gatewayId: g.id }}>
                  {gatewayName(g)}
                </Link>{' '}
                <span className="hint mono">{g.code}</span>
              </td>
              <td className="mono">{g.firmware ?? '—'}</td>
              <td className="mono">{g.radioFirmware ?? '—'}</td>
              <td>
                <GatewayUpdateState g={g} />
              </td>
              <td className="actions">{action(g)}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

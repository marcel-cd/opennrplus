// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useRef, useState } from 'react';
import {
  useDeleteGatewayImage,
  useGatewayImages,
  useStartGatewayUpdate,
  useUploadGatewayImage,
} from '../../hooks/api/gateway-images.js';
import { useGateways } from '../../hooks/api/gateways.js';
import { Card } from '../ui/Page.js';
import { GatewayImageList } from './GatewayImageList.js';
import { GatewayUpdateRows } from './GatewayUpdateRows.js';

/**
 * The gateways' own update (doc/gateway/update.org): one image carries
 * the host's firmware and its radio's; a gateway gets it on its own, one
 * at a time, from the operator's click. The newest image is the one sent
 * unless another is chosen.
 */
export function GatewayUpdates() {
  const images = useGatewayImages().data ?? [];
  const gateways = useGateways().data ?? [];
  const upload = useUploadGatewayImage();
  const remove = useDeleteGatewayImage();
  const start = useStartGatewayUpdate();
  const pick = useRef<HTMLInputElement>(null);
  const [chosenId, setChosenId] = useState<string>();
  const image = images.find((i) => i.id === chosenId) ?? images[0];

  return (
    <Card
      title="Gateways"
      hint="One image has the gateway's host and radio firmware. The gateway takes it while it runs, restarts into it, and goes back to its old one by itself if the new one does not reach its radio and this cloud."
      aside={
        <>
          <input
            ref={pick}
            type="file"
            accept=".bin"
            hidden
            onChange={(e) => {
              const f = e.target.files?.[0];
              e.target.value = ''; // the same file again is a change too
              if (f) upload.mutate(f, { onSuccess: (im) => setChosenId(im.id) });
            }}
          />
          <button
            type="button"
            className="btn"
            disabled={upload.isPending}
            onClick={() => pick.current?.click()}
          >
            {upload.isPending ? 'Adding…' : 'Add gateway image…'}
          </button>
        </>
      }
    >
      {images.length === 0 ? (
        <p className="hint">
          No gateway image yet: add gateway-&lt;version&gt;.bin of the gateway's build (make
          gateway-image).
        </p>
      ) : (
        <GatewayImageList
          images={images}
          chosen={image?.id}
          busy={remove.isPending}
          onChoose={setChosenId}
          onDelete={(im) => remove.mutate(im.id)}
        />
      )}
      {upload.error && <p className="error-text">{upload.error.message}</p>}
      {remove.error && <p className="error-text">{remove.error.message}</p>}
      {gateways.length > 0 && (
        <GatewayUpdateRows
          gateways={gateways}
          image={image}
          busy={start.isPending}
          onUpdate={(g, im) => start.mutate({ gatewayId: g.id, imageId: im.id })}
        />
      )}
      {start.error && <p className="error-text">{start.error.message}</p>}
    </Card>
  );
}

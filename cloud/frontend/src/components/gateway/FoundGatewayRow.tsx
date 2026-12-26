// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type FoundGateway, hwModelLabel } from '@opennrplus/shared';
import { useState } from 'react';
import { useIgnoreFoundGateway } from '../../hooks/api/gateway-adding.js';
import { ago, hex32, plural } from '../../lib/format.js';
import { setupPageUrl, shownAddress } from '../../lib/gateway-adding.js';
import { Hint } from '../ui/Page.js';
import { AddFoundForm } from './AddFoundForm.js';

/** One gateway that waits to be added: what it says about itself, Add and Ignore. */
export function FoundGatewayRow({ gateway: g }: { gateway: FoundGateway }) {
  const [adding, setAdding] = useState(false);
  const ignore = useIgnoreFoundGateway();
  const page = setupPageUrl(g.remoteIp);
  return (
    <div className="card found">
      <div className="head">
        <div className="what">
          <span className="fingerprint" title="The fingerprint of its key">
            {g.fingerprint}
          </span>
          <Hint>
            {g.hwModel ? `${hwModelLabel(g.hwModel)} · ` : ''}
            firmware <span className="mono">{g.firmware ?? 'not known'}</span> · address{' '}
            {page ? (
              <a
                className="mono"
                href={page}
                target="_blank"
                rel="noreferrer"
                title="Its setup page shows the fingerprint: open for 10 minutes after its button was held for 3 s"
              >
                {shownAddress(g.remoteIp)}
              </a>
            ) : (
              <span className="mono">{shownAddress(g.remoteIp)}</span>
            )}{' '}
            · found {ago(g.firstSeenAt)}
          </Hint>
          {g.networkId ? (
            <Hint>
              Runs its own network <span className="mono">{hex32(g.networkId)}</span> with{' '}
              {plural(g.networkNodes ?? 0, 'node')}
              {g.addsAs === 'owner' && ': added, it becomes this cloud’s network'}
              {g.addsAs === 'follower' && ': added, it follows this cloud’s network instead'}.
            </Hint>
          ) : null}
          {g.addsAs != null && !!g.networkNodes && (
            <Hint>
              If it was never in this cloud, somebody has to accept this cloud at the gateway after
              Add; its page then says how.
            </Hint>
          )}
          {g.addsAs == null && (
            <span className="error-text">
              Not added: this cloud has a network already, and only a gateway without nodes joins
              it. Remove its nodes at the gateway first.
            </span>
          )}
        </div>
        {!adding && (
          <div className="acts">
            <button
              type="button"
              className="btn"
              title="Hides it for a day"
              disabled={ignore.isPending}
              onClick={() => ignore.mutate(g.id)}
            >
              Ignore
            </button>
            <button
              type="button"
              className="btn primary"
              disabled={g.addsAs == null}
              onClick={() => setAdding(true)}
            >
              Add
            </button>
          </div>
        )}
      </div>
      {adding && <AddFoundForm gateway={g} onCancel={() => setAdding(false)} />}
    </div>
  );
}

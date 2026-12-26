// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { ACCEPT_CARE, acceptReason, acceptSteps } from '../../lib/gateway-accept.js';
import { gatewayLabel, setupPageUrl } from '../../lib/gateway-adding.js';
import { Hint, Status } from '../ui/Page.js';

/**
 * A gateway added with nodes of its own that has not connected yet: what
 * somebody has to do at it. Gone once the gateway is heard.
 */
export function AcceptAtGateway({ gateway: g }: { gateway: Gateway }) {
  const page = setupPageUrl(g.lanAddress);
  return (
    <section className="card pad" aria-label={`${gatewayLabel(g)} waits to be accepted`}>
      <Status tone="warn">{gatewayLabel(g)} waits to be accepted at the gateway</Status>
      <p>{acceptReason(g.waitsWithNodes ?? 0)}</p>
      <ol style={{ margin: 0, paddingLeft: 20 }}>
        {acceptSteps(g).map((s) => (
          <li key={s}>{s}</li>
        ))}
      </ol>
      <Hint>
        {page && (
          <>
            Its setup page:{' '}
            <a className="mono" href={page} target="_blank" rel="noreferrer">
              {page}
            </a>
            .{' '}
          </>
        )}
        {g.keyFingerprint && (
          <>
            Its fingerprint: <span className="mono">{g.keyFingerprint}</span>.{' '}
          </>
        )}
        {ACCEPT_CARE}
      </Hint>
    </section>
  );
}

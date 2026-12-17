// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { useFoundGateways } from '../../hooks/api/gateway-adding.js';
import { plural } from '../../lib/format.js';

const POLL_MS = 5000;

/** On the Gateways page: gateways wait to be added. Nothing while none does. */
export function FoundNotice() {
  const count = useFoundGateways(POLL_MS).data?.length ?? 0;
  if (count === 0) return null;
  return (
    <section className="banner info found-notice" aria-label="New gateways">
      <span>
        <b>{plural(count, 'new gateway')}</b> found in your network
      </span>
      <Link to="/gateways/add" className="btn small">
        {count === 1 ? 'Add it' : 'Add them'}
      </Link>
    </section>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { DEFAULT_OPEN_S, useJoining } from '../../hooks/useJoining.js';

/**
 * A gateway page's "Open joining here": opens it for the default time and
 * brings the joining panel into view, which shows what comes of it.
 */
export function OpenJoiningButton({ gatewayId }: { gatewayId: string }) {
  const join = useJoining(gatewayId);
  return (
    <button
      type="button"
      className="btn"
      disabled={join.busy || !join.canOpen}
      title={join.error ?? undefined}
      onClick={() => {
        join.openFor(DEFAULT_OPEN_S);
        document.getElementById('joining')?.scrollIntoView({ behavior: 'smooth' });
      }}
    >
      Open joining here
    </button>
  );
}

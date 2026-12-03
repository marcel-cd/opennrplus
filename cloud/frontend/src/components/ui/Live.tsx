// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import type { ReactNode } from 'react';
import { useChangeDiagnostics, useDiagnostics } from '../../hooks/api/diagnostics.js';

/**
 * Live values exist only while diagnostics are on (plan 6.3b, "only do
 * realtime"). The mark in a page's head says which: on, or a way to turn
 * them on.
 */
export function LiveMark() {
  const { data } = useDiagnostics();
  return data?.on ? (
    <Link to="/network/diagnostics" className="btn live" title="Live values; nothing is stored">
      Live · diagnostics on
    </Link>
  ) : (
    <Link to="/network/diagnostics" className="btn">
      Run diagnostics
    </Link>
  );
}

/** The place of live values while diagnostics are off. */
export function LiveOff({ what }: { what: string }) {
  const change = useChangeDiagnostics();
  return (
    <div className="note stack" style={{ alignItems: 'flex-start' }}>
      <span>
        {what} show while diagnostics are on: every gateway and node then reports what it knows
        every round. Nothing is stored.
      </span>
      <button
        type="button"
        className="btn small primary"
        disabled={change.isPending}
        onClick={() => change.mutate({ on: true })}
      >
        Turn diagnostics on
      </button>
    </div>
  );
}

/** `children` while on, else the note. */
export function WhenLive({ what, children }: { what: string; children: ReactNode }) {
  const { data } = useDiagnostics();
  return data?.on ? children : <LiveOff what={what} />;
}

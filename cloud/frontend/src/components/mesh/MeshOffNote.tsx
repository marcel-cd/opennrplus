// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useChangeDiagnostics } from '../../hooks/api/diagnostics.js';

/** Without diagnostics the parents are not known: what the drawing shows then. */
export function MeshOffNote() {
  const change = useChangeDiagnostics();
  return (
    <div className="mesh-off">
      <span>
        <b>Diagnostics show who hangs from whom.</b> Until they run, each node is drawn under the
        gateway its data comes through.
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

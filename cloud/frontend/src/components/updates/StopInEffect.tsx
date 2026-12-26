// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useStopUpdate } from '../../hooks/api/firmware.js';
import { useConfirm } from '../ConfirmProvider.js';

/** Ends a done update that stays in effect: from then on its file can be deleted. */
export function StopInEffect({ version, small }: { version: string; small?: boolean }) {
  const stop = useStopUpdate();
  const confirm = useConfirm();
  return (
    <>
      <button
        type="button"
        className={`btn${small ? ' small' : ''}`}
        disabled={stop.isPending}
        onClick={async () => {
          const ok = await confirm({
            title: 'Stop the update?',
            message: `Nodes that join later keep the firmware they have; the nodes that run ${version} keep it.`,
            confirmLabel: 'Stop',
          });
          if (ok) stop.mutate(undefined);
        }}
      >
        Stop
      </button>
      {stop.error && <span className="error-text">{stop.error.message}</span>}
    </>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Empty, Page } from '../../components/ui/Page.js';
import { RunningUpdate } from '../../components/updates/RunningUpdate.js';
import { StartUpdate } from '../../components/updates/StartUpdate.js';
import { useDevices } from '../../hooks/api/devices.js';
import { useFirmwareImages, useUpdateStatus } from '../../hooks/api/firmware.js';

/**
 * New firmware for the nodes over the mesh (plan 7.1c, doc/node/update.org):
 * one update at a time, in two steps — every node gets the file, then all
 * install it together.
 */
export function UpdatesPage() {
  const files = useFirmwareImages().data ?? [];
  const devices = useDevices().data ?? [];
  const st = useUpdateStatus();
  const s = st.data;
  const running = s && (s.step === 'bringing' || s.step === 'installing');
  const file = files.find((f) => f.id === s?.firmwareId);

  return (
    <Page
      title="Updates"
      sub="New firmware for your nodes, over the mesh, without a cable. First every node gets the new firmware while it keeps running the old one; then all install it together. A node that does not come back with it returns to its old firmware by itself."
    >
      {st.isLoading ? (
        <Empty title="Loading…" />
      ) : running && s && file ? (
        <RunningUpdate st={s} file={file} />
      ) : (
        <StartUpdate files={files} devices={devices} />
      )}
    </Page>
  );
}

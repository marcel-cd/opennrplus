// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Empty, Page } from '../../components/ui/Page.js';
import { GatewayUpdates } from '../../components/updates/GatewayUpdates.js';
import { InEffect } from '../../components/updates/InEffect.js';
import { RunningUpdate } from '../../components/updates/RunningUpdate.js';
import { StartUpdate } from '../../components/updates/StartUpdate.js';
import { useDevices } from '../../hooks/api/devices.js';
import { useFirmwareImages, useUpdateStatus } from '../../hooks/api/firmware.js';
import { modelsOnVersion } from '../../lib/update-versions.js';

/**
 * New firmware for the nodes over the mesh (doc/node/update.org):
 * one update at a time, in two steps — every node gets the file, then all
 * install it together. An update for several hardware models does this
 * for one model after the other. Below, the gateways' own update
 * (doc/gateway/update.org), one gateway at a time.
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
      sub="New firmware for your nodes over the mesh and for your gateways, without a cable."
    >
      {st.isLoading ? (
        <Empty title="Loading…" />
      ) : running && s && file ? (
        <RunningUpdate
          st={s}
          file={file}
          alsoDone={modelsOnVersion(files, devices, file.version, file.hwModel)}
        />
      ) : (
        <>
          {s?.step === 'done' && file && <InEffect file={file} />}
          <StartUpdate files={files} devices={devices} st={s} />
        </>
      )}
      <GatewayUpdates />
    </Page>
  );
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage, UpdateStatus } from '@opennrplus/shared';
import { modelName } from './update-text.js';

/** An update for several hardware models, in words: the model updated now, those after it. */
export interface UpdateOrder {
  now: string;
  after: string;
  note: string;
}

/**
 * The models are updated one after the other: the network
 * carries one file at a time. Null when no model follows the current one.
 */
export function updateOrder(
  file: Pick<FirmwareImage, 'hwModel' | 'version'>,
  st: Pick<UpdateStatus, 'next' | 'autoInstall'>,
): UpdateOrder | null {
  if (st.next.length === 0) return null;
  const now = modelName(file.hwModel);
  const models = st.next.map(
    (q) => modelName(q.hwModel) + (q.version === file.version ? '' : ` (${q.version})`),
  );
  return {
    now,
    after: `${models.join(', then ')}, once every ${now} node runs ${file.version}.`,
    note: st.autoInstall
      ? 'The models that follow install by themselves once their nodes have the firmware.'
      : 'You install once; the models that follow install by themselves.',
  };
}

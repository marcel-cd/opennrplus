// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateStatus } from '@opennrplus/shared';

/**
 * Whether the network needs this file: an update brings or installs it, it
 * waits for its turn, or the done update is still in effect. Such a file
 * is not deleted (the backend refuses it, too): the update is stopped first.
 */
export function neededByUpdate(
  st: Pick<UpdateStatus, 'step' | 'firmwareId' | 'next'> | undefined,
  fileId: string,
): boolean {
  if (!st || st.step === 'none' || st.step === 'stopped') return false;
  return st.firmwareId === fileId || st.next.some((n) => n.firmwareId === fileId);
}

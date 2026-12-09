// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { HW_MODELS_BY_CODE, type UpdateNode } from '@opennrplus/shared';

const REASONS: Record<string, string> = {
  no_key: 'it has no update key',
  wrong_key: 'the file does not open with its key',
  bad_image: 'the firmware in the file is damaged',
  no_room: 'not enough room on the node',
  flash_error: 'its flash failed',
};

export type Tone = 'ok' | 'live' | 'off' | 'err';

/** A node's place in the update, in words (plan 7.1c). */
export function nodeText(n: UpdateNode, version: string | null): { text: string; tone: Tone } {
  if (version && n.firmware === version && !n.passesOn) return { text: 'updated', tone: 'ok' };
  switch (n.state) {
    case 'receiving':
      return { text: `receiving, ${n.percent} %`, tone: 'live' };
    case 'waiting':
      return { text: 'waiting for its turn', tone: 'off' };
    case 'has_file':
      return { text: n.passesOn ? 'has it, passes it on' : 'has it', tone: 'ok' };
    case 'installing':
      return { text: 'installing, then restarting', tone: 'live' };
    case 'failed':
      return { text: `failed: ${REASONS[n.reason ?? ''] ?? 'unknown'}`, tone: 'err' };
    case 'not_in':
      return { text: 'not in this update', tone: 'off' };
    default:
      return { text: 'the update has not reached it yet', tone: 'off' };
  }
}

export const modelName = (code: number | null | undefined) =>
  code == null ? 'unknown model' : (HW_MODELS_BY_CODE[code]?.description ?? `model ${code}`);

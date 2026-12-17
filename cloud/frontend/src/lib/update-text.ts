// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { HW_MODELS_BY_CODE, type UpdateNode } from '@opennrplus/shared';

export const REASONS: Record<string, string> = {
  no_key: 'it has no update key',
  wrong_key: 'the firmware is for another product (its key does not open it)',
  bad_image: 'the firmware file is damaged',
  no_room: 'not enough room on the node',
  flash_error: 'its memory failed',
  not_started: 'the new firmware did not start: the node went back to the one before',
};

export type Tone = 'ok' | 'live' | 'off' | 'warn' | 'err';

/** Seconds a node has to respond to an update before the page says it has
 * not: a node that sleeps hears its gateway every 10 s (battery profile). */
export const ANSWER_S = 90;
/** Seconds after which a node that never responded counts as not
 * responding: the gateway notified it again meanwhile. */
export const GIVE_UP_S = 360;
/** Not heard from for this long: not reachable (its uplinks come every
 * few seconds, a sleeping node's keep-alive within a minute). */
export const UNREACHABLE_S = 180;

/** Where the update stands for the page: its step, since when. */
export interface UpdateClock {
  step: string;
  since: Date | null;
  now: number;
}

/** A node's place in the update, in words. */
export function nodeText(
  n: UpdateNode,
  version: string | null,
  clock?: UpdateClock,
): { text: string; tone: Tone } {
  if (version && n.firmware === version && !n.passesOn) return { text: 'updated', tone: 'ok' };
  // Its model, another product's file: the update does not wait for it.
  if (n.notItsFile && n.state === 'not_in') return { text: 'not its file', tone: 'off' };
  if (n.notItsFile && n.state !== 'failed') {
    return { text: "another product's file: passes it on", tone: 'off' };
  }
  switch (n.state) {
    case 'receiving':
      // All there: the node checks the file before it says it has it.
      return n.percent >= 100
        ? { text: 'downloaded, checking it', tone: 'live' }
        : { text: `downloading, ${n.percent} %`, tone: 'live' };
    case 'waiting':
      return { text: 'queued for download', tone: 'live' };
    case 'has_file':
      if (clock?.step === 'installing' && !n.passesOn) return notInstalled(n, clock);
      return { text: n.passesOn ? 'downloaded, passes it on' : 'downloaded', tone: 'ok' };
    case 'installing':
      return { text: 'installing, then restarting', tone: 'live' };
    case 'failed':
      return { text: `failed: ${REASONS[n.reason ?? ''] ?? 'unknown'}`, tone: 'err' };
    case 'not_in':
      return { text: 'not part of this update', tone: 'off' };
    default:
      return silent(n, clock);
  }
}

/** Not heard from in this update yet: notified and waiting, or not responding. */
function silent(n: UpdateNode, clock?: UpdateClock): { text: string; tone: Tone } {
  if (!clock || clock.step === 'stopped' || clock.step === 'none' || !clock.since) {
    return { text: 'download not started', tone: 'off' };
  }
  if (!n.seenAt || (clock.now - new Date(n.seenAt).getTime()) / 1000 >= UNREACHABLE_S) {
    return { text: 'not reachable', tone: 'warn' };
  }
  // Over the API a date is text: read it as one.
  const waited = (clock.now - new Date(clock.since).getTime()) / 1000;
  if (waited < ANSWER_S) {
    return { text: 'notified, download not started yet', tone: 'live' };
  }
  if (waited < GIVE_UP_S) {
    return { text: 'download not started yet, notified again', tone: 'live' };
  }
  return { text: 'download not started', tone: 'warn' };
}

/* Has the file, the install sent, not begun yet: on its way, then late. */
function notInstalled(n: UpdateNode, clock: UpdateClock): { text: string; tone: Tone } {
  if (!n.seenAt || (clock.now - new Date(n.seenAt).getTime()) / 1000 >= UNREACHABLE_S) {
    return { text: 'not reachable', tone: 'warn' };
  }
  const waited = clock.since ? (clock.now - new Date(clock.since).getTime()) / 1000 : 0;
  return waited < GIVE_UP_S
    ? { text: 'install sent, not started yet', tone: 'live' }
    : { text: 'has not installed', tone: 'warn' };
}

export const modelName = (code: number | null | undefined) =>
  code == null ? 'unknown model' : (HW_MODELS_BY_CODE[code]?.description ?? `model ${code}`);

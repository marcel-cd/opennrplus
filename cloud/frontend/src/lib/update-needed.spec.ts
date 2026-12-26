// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { UpdateStatus } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import { neededByUpdate } from './update-needed.js';

const st = (step: UpdateStatus['step']) => ({
  step,
  firmwareId: 'now',
  next: [{ firmwareId: 'later', version: '0.2.0', hwModel: 65 }],
});

describe('a firmware file the network needs', () => {
  it.each(['bringing', 'installing', 'done'] as const)(
    '%s: the current one, those after it',
    (s) => {
      expect(neededByUpdate(st(s), 'now')).toBe(true);
      expect(neededByUpdate(st(s), 'later')).toBe(true);
      expect(neededByUpdate(st(s), 'other')).toBe(false);
    },
  );

  it('none without an update, or once it is stopped', () => {
    expect(neededByUpdate(undefined, 'now')).toBe(false);
    expect(neededByUpdate(st('stopped'), 'now')).toBe(false);
    expect(neededByUpdate({ step: 'none', firmwareId: null, next: [] }, 'now')).toBe(false);
  });
});

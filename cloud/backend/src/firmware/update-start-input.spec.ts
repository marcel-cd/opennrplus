// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { StartUpdateInput } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';

const A = '00000000-0000-4000-8000-0000000000aa';
const B = '00000000-0000-4000-8000-0000000000bb';

describe('the body of POST /api/updates/start', () => {
  it('takes the files of an update as a list', () => {
    expect(StartUpdateInput.parse({ firmwareIds: [A, B] })).toEqual({ firmwareIds: [A, B] });
  });

  it('takes a single firmwareId as a list of one', () => {
    expect(StartUpdateInput.parse({ firmwareId: A })).toEqual({ firmwareIds: [A] });
  });

  it('refuses an empty list and a body without a file', () => {
    expect(StartUpdateInput.safeParse({ firmwareIds: [] }).success).toBe(false);
    expect(StartUpdateInput.safeParse({}).success).toBe(false);
    expect(StartUpdateInput.safeParse({ firmwareIds: ['no-uuid'] }).success).toBe(false);
  });
});

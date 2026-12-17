// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';
import { UserId } from './ids.js';

// The single operator account (seeded from OPERATOR_* env at boot).
export const User = z.object({
  id: UserId,
  email: z.string().email(),
  name: z.string().min(1).max(120),
  locale: z.string().default('de-DE'),
  createdAt: z.coerce.date(),
  updatedAt: z.coerce.date(),
});
export type User = z.infer<typeof User>;

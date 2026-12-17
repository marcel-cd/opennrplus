// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { defineConfig } from 'vitest/config';

// The specs that load config/env.ts need its required SECRETS_KEY: a key of
// the tests, never a cloud's.
export default defineConfig({
  test: {
    env: { SECRETS_KEY: Buffer.alloc(32, 0x5e).toString('base64') },
  },
});

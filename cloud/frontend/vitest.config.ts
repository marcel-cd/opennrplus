// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { defineConfig } from 'vitest/config';

// The UI's logic in lib/: plain functions, no browser, none of the app's
// Vite plugins (the router's would write its route tree).
export default defineConfig({
  test: {
    include: ['src/**/*.spec.ts'],
    environment: 'node',
  },
});

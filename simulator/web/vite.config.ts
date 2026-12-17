// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { fileURLToPath } from 'node:url';
import react from '@vitejs/plugin-react';
import { defineConfig } from 'vite';

const here = (p: string) => fileURLToPath(new URL(p, import.meta.url));

// The page is static files with relative URLs (base './'): the website
// carries them under a path of its own, behind a strict Content Security
// Policy — no inline script or style, no data: fonts, the worker a file of
// its own. Everything hashed goes to assets/. The engine is its
// WebAssembly build (simulator/engine, `make wasm`); the examples, the
// settings file and the settings' names are read from the repository at
// the build.
export default defineConfig({
  base: './',
  plugins: [react()],
  resolve: {
    alias: { 'onrp-sim': here('../engine/build/onrp-sim.mjs') },
  },
  // The engine's module also runs in Node.js (the test): its import of
  // node:module is in a branch a browser never takes, and stays as it is.
  worker: { format: 'es', rolldownOptions: { external: ['node:module'] } },
  server: {
    port: 5174,
    strictPort: true,
    // The engine's build, its scenarios and the firmware's settings file.
    fs: { allow: [here('../..')] },
  },
  build: {
    target: 'es2022',
    sourcemap: false, // the source is in the repository; the website stays lean
    assetsInlineLimit: 0,
    chunkSizeWarningLimit: 800,
  },
});

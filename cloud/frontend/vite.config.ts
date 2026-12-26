// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { execSync } from 'node:child_process';
import { tanstackRouter } from '@tanstack/router-plugin/vite';
import react from '@vitejs/plugin-react';
import { defineConfig, loadEnv } from 'vite';
import { cspPlugin } from './csp.js';

// Cloud version shown in the UI; the footer tracks your checkout.
function resolveVersion(): string {
  try {
    // Monorepo: only the cloud's own tags (cloud/0.1.0 -> 0.1.0).
    return execSync('git describe --tags --always --match "cloud/*"', { encoding: 'utf8' })
      .trim()
      .replace(/^cloud\//, '');
  } catch {
    return 'dev';
  }
}

export default defineConfig(({ mode }) => ({
  define: { __APP_VERSION__: JSON.stringify(resolveVersion()) },
  plugins: [
    tanstackRouter({ target: 'react', autoCodeSplitting: true }),
    react(),
    // The API's host as lib/api.ts has it.
    cspPlugin(loadEnv(mode, import.meta.dirname, 'VITE_').VITE_API_URL ?? ''),
  ],
  server: {
    port: 5173,
    host: true, // listen on 0.0.0.0 so the UI is reachable from the LAN
    strictPort: true,
    // Proxy the API so the frontend and backend share an origin in dev:
    // same-origin requests need no CORS and keep the session cookie simple.
    proxy: {
      '/api': {
        target: 'http://localhost:3000',
        changeOrigin: false,
        // Socket.IO's upgrade path rides through /api/realtime. Without this
        // flag Vite returns 404 on the websocket handshake.
        ws: true,
      },
    },
  },
  preview: { port: 5173 },
  build: { target: 'es2022', sourcemap: true },
}));

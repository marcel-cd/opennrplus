// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';
import type { Plugin } from 'vite';

/**
 * The page's Content-Security-Policy: a second barrier behind the checks
 * in the code. The browser runs only this site's own script files, so
 * neither a "javascript:" URL nor a script that got into the page runs.
 * `apiUrl`: the API's host if it is another one than the page's.
 */
export function contentSecurityPolicy(apiUrl: string, nonce?: string): string {
  const api = apiUrl ? new URL(apiUrl).origin : '';
  return [
    "default-src 'self'",
    // Only `vite dev` has a script inside the page, with the nonce.
    `script-src 'self'${nonce ? ` 'nonce-${nonce}'` : ''}`,
    // The charts and the mesh drawing set style attributes.
    "style-src 'self' 'unsafe-inline'",
    "img-src 'self' data:",
    "font-src 'self' data:",
    // The API and its Socket.IO connection.
    `connect-src 'self'${api ? ` ${api} ${api.replace(/^http/, 'ws')}` : ''}`,
    "object-src 'none'",
    "base-uri 'none'",
    "form-action 'self'",
  ].join('; ');
}

/** Puts the policy into index.html, whoever serves it: `vite dev` or the built files. */
export function cspPlugin(apiUrl: string): Plugin {
  let nonce: string | undefined;
  return {
    name: 'onrp-csp',
    config: (_config, { command, isPreview }) => {
      if (command !== 'serve' || isPreview) return;
      nonce = randomBytes(16).toString('base64');
      return { html: { cspNonce: nonce } };
    },
    transformIndexHtml: () => [
      {
        tag: 'meta',
        attrs: {
          'http-equiv': 'Content-Security-Policy',
          content: contentSecurityPolicy(apiUrl, nonce),
        },
        injectTo: 'head-prepend',
      },
    ],
  };
}

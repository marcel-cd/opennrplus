// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { contentSecurityPolicy } from '../../csp.js';

describe("the page's Content-Security-Policy", () => {
  it('runs only script files of this site', () => {
    const p = contentSecurityPolicy('');
    expect(p).toContain("script-src 'self';");
    expect(p).toContain("connect-src 'self';");
  });

  it('with the API on another host: that host too, for Socket.IO as well', () => {
    expect(contentSecurityPolicy('https://api.test/')).toContain(
      "connect-src 'self' https://api.test wss://api.test;",
    );
  });

  it('the development server marks its own script with the nonce', () => {
    expect(contentSecurityPolicy('', 'abc')).toContain("script-src 'self' 'nonce-abc';");
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Stands for this site's own origin: a path resolved against it stays on it.
const BASE = 'http://this-site.invalid';

// Browsers drop tabs and line breaks from a URL and read "\" as "/".
// biome-ignore lint/suspicious/noControlCharactersInRegex: they are what is refused
const NEVER_IN_A_PATH = /[\u0000-\u001f\u007f\\]/;

/**
 * Where the browser may go after the login: `wanted` if it is a path of
 * this site ("/nodes?x=1#y"), else "/". `wanted` comes from the page's
 * URL, so anybody who sends a link chose it: another site, a
 * "javascript:" URL and anything that is not a string are refused.
 */
export function sameSitePath(wanted: unknown): string {
  if (typeof wanted !== 'string' || !wanted.startsWith('/') || NEVER_IN_A_PATH.test(wanted)) {
    return '/';
  }
  let url: URL;
  try {
    url = new URL(wanted, BASE);
  } catch {
    return '/';
  }
  const path = url.pathname + url.search + url.hash;
  // "//host" is another site, also when it only comes out so: "/.//host".
  return url.origin === BASE && !path.startsWith('//') ? path : '/';
}

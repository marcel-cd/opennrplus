// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { describe, expect, it } from 'vitest';
import { sameSitePath } from './same-site-path.js';

/** Where a browser on this cloud's page ends up, as it resolves a URL. */
const lands = (to: string) => new URL(to, 'http://cloud.test:5173/login');

describe('after the login the browser stays on this site', () => {
  it.each([
    '/',
    '/nodes',
    '/nodes?x=1#y',
    '/gateways/6a480a9b-986a-4213-b63d-c95fadb0957b',
    '/network/airtime?tab=%22a%20b%22',
    '/nodes?next=https://other.test/', // only a value of its own page
  ])('goes to %s', (path) => {
    expect(sameSitePath(path)).toBe(path);
  });

  it.each([
    ['a script', 'javascript:alert(1)'],
    ['a script in capitals', 'JaVaScRiPt:alert(1)'],
    ['a script behind a space', ' javascript:alert(1)'],
    ['a script behind a control character', '\u0001javascript:alert(1)'],
    ['a script with a line break in it', 'java\nscript:alert(1)'],
    ['a script, encoded', 'javascript%3Aalert(1)'],
    ['data', 'data:text/html,<script>alert(1)</script>'],
    ['a blob', 'blob:http://cloud.test:5173/6a480a9b'],
    ['another site', 'https://other.test/'],
    ['another site without slashes', 'https:other.test'],
    ['another site, the same scheme', '//other.test/login'],
    ['three slashes', '///other.test'],
    ['a backslash', '/\\other.test'],
    ['two backslashes', '\\\\other.test'],
    ['a backslash further on', '/nodes\\..\\..//other.test'],
    ['a tab between the slashes', '/\t/other.test'],
    ['a line break between the slashes', '/\r\n/other.test'],
    ['a space in front', ' //other.test'],
    ['a dot that goes away', '/.//other.test'],
    ['a step up that goes away', '/nodes/..//other.test'],
    ['an encoded dot that goes away', '/%2e//other.test'],
    ['encoded slashes in front', '%2F%2Fother.test'],
    ['a user and a password', 'http://cloud.test:5173@other.test/'],
    ['a user and a password, the same scheme', '//cloud.test:5173@other.test/'],
    ['a path without its slash', 'nodes'],
    ['nothing', ''],
  ])('%s: the first page', (_what, wanted) => {
    expect(sameSitePath(wanted)).toBe('/');
  });

  it.each([
    ['a list', ['javascript:alert(1)']],
    ['a list of a path', ['//other.test']],
    ['an object', { toString: () => 'javascript:alert(1)' }],
    ['a number', 1],
    ['true', true],
    ['null', null],
    ['none', undefined],
  ])('no string but %s: the first page', (_what, wanted) => {
    expect(sameSitePath(wanted)).toBe('/');
  });

  it('whatever comes out is on this site', () => {
    const parts = [
      '/',
      '//',
      '\\',
      '.',
      '..',
      '%2f',
      '%5c',
      '%2e',
      '\t',
      ' ',
      '@',
      ':',
      '?',
      '#',
      'a',
    ];
    for (const a of parts)
      for (const b of parts)
        for (const c of parts)
          for (const tail of ['other.test', '/other.test', 'javascript:alert(1)']) {
            const url = lands(sameSitePath(`${a}${b}${c}${tail}`));
            expect(url.origin, `${a}${b}${c}${tail}`).toBe('http://cloud.test:5173');
          }
  });
});

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The check that matters (doc/simulator/web.org, "Checked by"): for every
// example, the text the page runs — read and written back by the
// scenario model, fed as the page feeds it (plan.ts, exec.ts) to the same
// WebAssembly build — gives exactly the events of the command line,
// `onrp-sim <settings file> <scenario>`.

import { spawnSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { fileURLToPath, pathToFileURL } from 'node:url';
import type { SimModule, SimOptions } from 'onrp-sim';
import { describe, expect, it } from 'vitest';
import { engineOf, feed } from '../src/run/exec';
import { plan } from '../src/run/plan';
import { EXAMPLES } from '../src/scenario/examples';
import { read, write } from '../src/scenario/model';
import { SETTINGS_FILE } from '../src/scenario/settings';

const at = (p: string) => fileURLToPath(new URL(p, import.meta.url));
const CLI = at('../../engine/build/onrp-sim');
const WASM = at('../../engine/build/onrp-sim.mjs');
const CONF = at('../../../firmware/conf/dev.conf');
const SCENARIOS = at('../../engine/scenarios/');

type Factory = (o?: SimOptions) => Promise<SimModule>;

async function pageEvents(text: string): Promise<{ events: string; cut: boolean }> {
  const createSim = (await import(pathToFileURL(WASM).href)).default as Factory;
  const engine = engineOf(await createSim());
  const feeds = plan(write(read(text)), SETTINGS_FILE.text);
  let events = '';
  feed(engine, feeds, 0, feeds.length, (c) => {
    events += c.text;
  });
  return {
    events,
    cut: feeds.some((f, i) => i > 0 && f.ms > 0 && feeds[i - 1]!.line === f.line && !f.settings),
  };
}

function cliEvents(id: string, text: string): string {
  const file = `${SCENARIOS}${id}.sim`;
  const fromFile = existsSync(file);
  const r = spawnSync(CLI, [CONF, fromFile ? file : '-'], {
    input: fromFile ? undefined : text,
    encoding: 'utf8',
    maxBuffer: 64 << 20,
  });
  if (r.error) throw r.error;
  return r.stdout;
}

describe('the page gives the command line’s events', () => {
  it('has the engine built (make -C ../engine cli wasm)', () => {
    expect(existsSync(CLI) && existsSync(WASM)).toBe(true);
  });

  for (const ex of EXAMPLES) {
    it(`${ex.id}: the same events`, async () => {
      const cli = cliEvents(ex.id, ex.text);
      const page = await pageEvents(ex.text);
      expect(cli.length).toBeGreaterThan(0);
      expect(page.cut).toBe(true); // its runs were fed in steps
      // Compared as lines: a difference names its line.
      expect(page.events.split('\n')).toEqual(cli.split('\n'));
    });
  }

  it('a line longer than the command line reads at once: the same pieces', async () => {
    // fgets() into 160 octets: the rest of a long line is a command of its own.
    const long = `# ${'a long comment '.repeat(12)}\nnode far${'x'.repeat(170)} 1 2\n`;
    const text = `${long}${EXAMPLES.find((e) => e.id === 'line5')!.text}`;
    const cli = cliEvents('not-a-file', text);
    const page = await pageEvents(text);
    expect(cli).toContain('"ev":"err"');
    expect(page.events.split('\n')).toEqual(cli.split('\n'));
  });
});

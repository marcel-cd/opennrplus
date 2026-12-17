// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The WebAssembly build fed like the command line: `node test/run.mjs <scenario>`.
import { readFileSync } from 'node:fs';
import createSim from '../build/onrp-sim.mjs';

const sim = await createSim();
const exec = sim.cwrap('eng_exec', 'number', ['string']);
const out = sim.cwrap('eng_out', 'string', []);
let text = '';
for (const line of readFileSync(process.argv[2], 'utf8').split('\n')) {
  exec(line);
  text += out();
}
process.stdout.write(text);

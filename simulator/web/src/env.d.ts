// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/// <reference types="vite/client" />

// The engine's WebAssembly build (simulator/engine, `make wasm`):
// Emscripten's module factory with eng_exec and eng_out exported
// (doc/simulator/engine.org, "In a web page").
declare module 'onrp-sim' {
  export interface SimModule {
    cwrap(name: 'eng_exec', ret: 'number', args: ['string']): (line: string) => number;
    cwrap(name: 'eng_out', ret: 'string', args: []): () => string;
  }
  export interface SimOptions {
    locateFile?: (path: string, dir: string) => string;
  }
  const createSim: (opts?: SimOptions) => Promise<SimModule>;
  export default createSim;
}

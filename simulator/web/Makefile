# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The simulator in the browser: a static page around the engine's
# WebAssembly build (../engine). pnpm with the Node.js of the setup
# folder (`make setup`, setup/sdk.mk), as the cloud has it. `make help`.

-include .makelocal
include ../../setup/sdk.mk

PNPM = $(ONRP_SETUP) check node && pnpm
ENGINE := ../engine

.PHONY: help setup install dev build test typecheck lint format engine clean pnpm

help:
	@echo "make setup      Node.js, pnpm and Emscripten, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make install    the packages (pnpm install)"
	@echo "make dev        the page in watch mode: http://localhost:5174/"
	@echo "make build      dist/: the page as static files (relative URLs), the engine's"
	@echo "                WebAssembly build first"
	@echo "make test       the scenario model, and every example gives the command line's"
	@echo "                events (Node.js with the same WebAssembly build)"
	@echo "make typecheck | lint | format"
	@echo "make clean      remove dist/"
	@echo "make pnpm ARGS=\"...\"  any other pnpm command"

setup:
	$(ONRP_SETUP) node emsdk ncs

install:
	$(PNPM) install

# Installed again when the package list changed.
node_modules/.modules.yaml: package.json pnpm-lock.yaml
	$(PNPM) install --frozen-lockfile
	@touch $@

# The engine: build/onrp-sim.mjs + .wasm for the page, build/onrp-sim for
# the comparison with the command line.
engine:
	@$(MAKE) --no-print-directory -C $(ENGINE) wasm

dev: node_modules/.modules.yaml engine
	$(PNPM) dev

build: node_modules/.modules.yaml engine
	$(PNPM) build

test: node_modules/.modules.yaml engine
	@$(MAKE) --no-print-directory -C $(ENGINE) cli
	$(PNPM) test

typecheck lint format: node_modules/.modules.yaml
	$(PNPM) $@

clean:
	rm -rf dist

pnpm:
	$(PNPM) $(ARGS)

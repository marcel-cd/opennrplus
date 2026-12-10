# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# The simulator as a program (plan 9.1): the stack's portable code, its
# simulator and the engine — for the command line (the PC's compiler) and
# for a web page (WebAssembly, Emscripten). `make help`.

# The tools come from the setup folder (`make setup`, setup/sdk.mk):
# Emscripten, Node.js for the WebAssembly test, the SDK's Kconfig for the
# settings' defaults.
include ../../setup/sdk.mk

STACK := ../../firmware/stack
EMCC  ?= $(EMSDK_DIR)/upstream/emscripten/emcc
CC    ?= cc

# The stack's portable sources, as its plain-C check takes them.
STACK_SRC := $(filter-out $(STACK)/src/mac/config/cfg_pb.c $(STACK)/src/mac/sec/aes_oberon.c, \
               $(wildcard $(STACK)/src/phy/*.c $(STACK)/src/mac/pdu/*.c $(STACK)/src/mac/config/*.c \
                          $(STACK)/src/mac/core/*.c $(STACK)/src/mac/sec/*.c $(STACK)/src/dlc/*.c \
                          $(STACK)/src/cvg/*.c $(STACK)/src/net/*.c $(STACK)/src/cdd/*.c \
                          $(STACK)/src/ota/*.c $(STACK)/src/node/*.c \
                          $(STACK)/sim/src/*.c))
ENG_SRC := src/eng_out.c src/eng_hooks.c src/eng_net.c src/eng_cmd.c src/eng_conf.c \
           src/eng_traffic.c src/eng_metrics.c src/eng_report.c src/eng_findings.c \
           src/eng_state.c
# The developer's app on a node: the command line loads it (simulator/app/);
# a web page has none.
ENG_APP_SRC := src/eng_app.c src/eng_app_hooks.c
ENG_HDR := src/eng_priv.h src/eng_app.h include/sim_engine.h ../app/include/sim_app.h
CONF_H  := $(STACK)/build-test/plain/onrp_conf.h
FLAGS   := -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -I$(STACK)/include -I$(STACK)/sim/include \
           -Iinclude -I../app/include -DCONFIG_ONRP_NODE_ROUTING=1 -include $(CONF_H)
# The app's copies take the stack's functions from the program.
CLI_LINK := -rdynamic -ldl -lm
WASM_FLAGS := -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,worker,node -sALLOW_MEMORY_GROWTH=1 \
              -sINITIAL_MEMORY=67108864 -sEXPORTED_FUNCTIONS=_eng_exec,_eng_out \
              -sEXPORTED_RUNTIME_METHODS=cwrap

.PHONY: help setup all cli wasm check test clean

help:
	@echo "make setup   the tools, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make cli     build/onrp-sim: the simulator on the command line"
	@echo "make wasm    build/onrp-sim.mjs + .wasm: the same for a web page"
	@echo "make check   every scenario gives the same events from both"
	@echo "make test    the examples do what their stories say"
	@echo "make clean   remove what the three made"

all: cli wasm

setup:
	$(ONRP_SETUP) ncs emsdk node

# The settings' defaults as a header: the stack's Makefile makes it.
$(CONF_H):
	@$(MAKE) --no-print-directory -C $(STACK) build-test/plain/onrp_conf.h

cli: build/onrp-sim
build/onrp-sim: $(STACK_SRC) $(ENG_SRC) $(ENG_APP_SRC) src/eng_cli.c $(ENG_HDR) $(CONF_H)
	@mkdir -p build
	$(CC) $(FLAGS) -o $@ $(STACK_SRC) $(ENG_SRC) $(ENG_APP_SRC) src/eng_cli.c $(CLI_LINK)

wasm: build/onrp-sim.mjs
build/onrp-sim.mjs: $(STACK_SRC) $(ENG_SRC) src/eng_app_none.c $(ENG_HDR) $(CONF_H)
	$(call onrp-need,emsdk)
	@mkdir -p build
	$(EMCC) $(FLAGS) $(WASM_FLAGS) -o $@ $(STACK_SRC) $(ENG_SRC) src/eng_app_none.c

# The same scenario, the same events: on the PC and in WebAssembly.
check: cli wasm
	$(call onrp-need,node)
	@for s in scenarios/*.sim; do \
		build/onrp-sim $$s > build/cli.out && node test/run.mjs $$s > build/wasm.out && \
		cmp -s build/cli.out build/wasm.out && \
		echo "$$s: $$(wc -l < build/cli.out) events, the same from both" || \
		{ echo "$$s: DIFFERENT"; exit 1; }; \
	done

test: cli
	@$(PYTHON3) test/stories.py

clean:
	rm -f build/onrp-sim build/onrp-sim.mjs build/onrp-sim.wasm build/cli.out build/wasm.out

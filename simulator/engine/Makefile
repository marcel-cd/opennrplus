# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The simulator as a program: the stack's portable code, its
# simulator and the engine — for the command line (the PC's compiler) and
# for a web page (WebAssembly, Emscripten). `make help`.

# The tools come from the setup folder (`make setup`, setup/sdk.mk):
# Emscripten, Node.js for the WebAssembly test, the SDK's Kconfig for the
# settings' defaults.
include ../../setup/sdk.mk
# The checked build: the compiler's sanitizers.
include ../san.mk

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

# "yes" where $(CC) builds and starts a program with the sanitizers: a
# compiler may come without their runtime. Asked by the recipes that need
# it, once each.
san-have = $(shell mkdir -p build && echo 'int main(void) { return 0; }' > build/san-probe.c && \
	$(CC) $(SAN_FLAGS) -o build/san-probe build/san-probe.c 2>/dev/null && build/san-probe && echo yes)

# What the tests run: the checked program (../san.mk), or the fast one
# where the compiler has no sanitizers (the test says so in one line;
# SAN=1: it fails then, for a check that must not lose them unnoticed).
SAN     ?=
TEST_SIM = $(if $(san-have),build/onrp-sim-san,build/onrp-sim)
NO_SAN  := $(CC) has no sanitizers here: run with the program as developers use it, unchecked

.PHONY: help setup all cli san wasm check test plain-check clean

help:
	@echo "make setup   the tools, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make cli     build/onrp-sim: the simulator on the command line"
	@echo "make san     build/onrp-sim-san: the same with the compiler's sanitizers,"
	@echo "             slower; a fault in memory or in the arithmetic ends it with a report"
	@echo "make wasm    build/onrp-sim.mjs + .wasm: the same for a web page"
	@echo "make check   every scenario gives the same events from all three"
	@echo "make test    the examples do what their stories say, in the checked program"
	@echo "             (both: SAN=1 fails where the compiler has no sanitizers)"
	@echo "make plain-check  compile the engine's files one by one, a warning stops it"
	@echo "make clean   remove what they made"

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

# The checked program: a second one beside the fast one, so that neither
# is built again when the other is used, and `make check` has both.
san: build/onrp-sim-san
build/onrp-sim-san: $(STACK_SRC) $(ENG_SRC) $(ENG_APP_SRC) src/eng_cli.c src/eng_san.c $(ENG_HDR) $(CONF_H) \
		    ../san.mk
	@mkdir -p build
	$(CC) $(FLAGS) $(SAN_FLAGS) -o $@ $(STACK_SRC) $(ENG_SRC) $(ENG_APP_SRC) src/eng_cli.c \
		src/eng_san.c $(CLI_LINK)

wasm: build/onrp-sim.mjs
build/onrp-sim.mjs: $(STACK_SRC) $(ENG_SRC) src/eng_app_none.c $(ENG_HDR) $(CONF_H)
	$(call onrp-need,emsdk)
	@mkdir -p build
	$(EMCC) $(FLAGS) $(WASM_FLAGS) -o $@ $(STACK_SRC) $(ENG_SRC) src/eng_app_none.c

# The same scenario, the same events: on the PC and in WebAssembly, and
# from the checked program, which also reports no fault on the way.
check: cli wasm
	$(call onrp-need,node)
	@san=$(TEST_SIM); n="all three"; \
	[ $$san != build/onrp-sim ] || { echo "$(NO_SAN)"; n=both; [ "$(SAN)" != 1 ] || exit 1; }; \
	$(MAKE) --no-print-directory $$san || exit 1; \
	for s in scenarios/*.sim; do \
		build/onrp-sim $$s > build/cli.out && node test/run.mjs $$s > build/wasm.out && \
		cmp -s build/cli.out build/wasm.out || { echo "$$s: DIFFERENT"; exit 1; }; \
		$$san $$s > build/san.out && cmp -s build/cli.out build/san.out || \
		{ echo "$$s: the checked program reports a fault, or gives other events"; exit 1; }; \
		echo "$$s: $$(wc -l < build/cli.out) events, the same from $$n"; \
	done

test:
	@san=$(TEST_SIM); \
	[ $$san != build/onrp-sim ] || { echo "$(NO_SAN)"; [ "$(SAN)" != 1 ] || exit 1; }; \
	$(MAKE) --no-print-directory $$san && ONRP_SIM=$$san $(PYTHON3) test/stories.py

# The engine's own files one by one, nothing kept, a warning an error (the
# stack's go through its own plain-check). With a compiler that checks more
# than it builds: `make analyze` at the top of the repository.
plain-check: $(CONF_H)
	@for f in $(ENG_SRC) $(ENG_APP_SRC) src/eng_app_none.c src/eng_cli.c; do \
		$(CC) $(FLAGS) -Werror -c -o /dev/null $$f || exit 1; \
	done
	@echo "plain C: $(words $(ENG_SRC) $(ENG_APP_SRC) none cli) files of the engine"

clean:
	rm -f build/onrp-sim build/onrp-sim-san build/onrp-sim.mjs build/onrp-sim.wasm \
		build/cli.out build/wasm.out build/san.out build/san-probe build/san-probe.c \
		build/seed-*.sim

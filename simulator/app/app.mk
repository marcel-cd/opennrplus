# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# A node app in the simulator (doc/simulator/engine.org, "Your own app"):
# `make sim` in the app's folder. apps/app.mk includes this.
#
# The app's own sources (every .c under src/), unchanged, for the PC: a
# shared library with the part of Zephyr's API in include/zephyr/ and the
# node of src/app_node.c; the simulator loads a copy per node. Its
# settings are those of its board build (the app's own CONFIG_*, from
# build-<board>/<app>/zephyr/.../autoconf.h; made by `make build` first
# when missing or older than prj.conf / Kconfig), the stack's those of
# the simulator. Then the scenarios in sim/ run behind the settings file.
#
# `make sim SAN=1` is the checked run (../san.mk): the app and the
# simulator with the compiler's sanitizers, in files of their own beside
# the fast ones. A fault in the app's memory or arithmetic ends the run
# with a report and fails it. A line of the report inside the app names
# the node's copy of the library, gone by then, and an offset:
# `addr2line -e build-sim/app-san.so <offset>` gives the source line.

SAN          ?=
SIM_SAN      := $(filter-out 0,$(SAN))
SIM_DIR      := $(ONRP_ROOT)/simulator
SIM_ENGINE   := $(SIM_DIR)/engine/build/onrp-sim$(if $(SIM_SAN),-san)
SIM_OUT      := build-sim
SIM_LIB      := $(SIM_OUT)/app$(if $(SIM_SAN),-san).so
SIM_CONF     := $(SIM_OUT)/app_conf.h
SIM_AUTOCONF := $(BUILDDIR)/$(APP_IMAGE)/zephyr/include/generated/zephyr/autoconf.h
SIM_STACK    := $(ONRP_ROOT)/firmware/stack/build-test/plain/onrp_conf.h
SIM_APP_SRC  := $(shell find $(APP_SRC)/src -name '*.c' 2>/dev/null)
SIM_APP_HDR  := $(shell find $(APP_SRC)/src $(APP_SRC)/include -name '*.h' 2>/dev/null)
SIM_LIB_SRC  := $(wildcard $(SIM_DIR)/app/src/*.c)
SIM_LIB_HDR  := $(shell find $(SIM_DIR)/app/include $(SIM_DIR)/app/src -name '*.h')
SCENARIO     ?= $(wildcard $(APP_SRC)/sim/*.sim)
SIM_SETTINGS := $(ONRP_CONF_FILE)

# The simulator's stack: its settings, a node that may route. The app's
# main() is called when its node is switched on; ONRP_SIM_APP says where
# it runs (for a stand-in of what the simulator does not have).
SIM_CFLAGS := -std=gnu11 -O1 -g -fPIC -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter \
	-I$(SIM_DIR)/app/include -I$(ONRP_ROOT)/firmware/stack/include \
	-I$(APP_SRC)/src -I$(APP_SRC)/include \
	-DCONFIG_ONRP_NODE_ROUTING=1 -include $(SIM_STACK) -include $(SIM_CONF) \
	-Dmain=onrp_app_main -DONRP_SIM_APP=1
include $(SIM_DIR)/san.mk
SIM_CFLAGS += $(if $(SIM_SAN),$(SAN_FLAGS))
ifeq ($(shell uname -s),Darwin)
  SIM_LDFLAGS := -bundle -undefined dynamic_lookup
else
  SIM_LDFLAGS := -shared -Wl,-Bsymbolic
endif

.PHONY: sim sim-build

# One run per scenario, each in a world of its own behind the settings file;
# with several, a "scenario" event names the file before its events. Fails
# when one does.
sim: sim-build
	$(need-conf)
	@test -n "$(SCENARIO)" || (echo "No scenario: sim/*.sim in the app's folder, or SCENARIO=<file>."; exit 1)
	@rc=0; for s in $(SCENARIO); do \
		[ $(words $(SCENARIO)) -eq 1 ] || printf '{"ev":"scenario","file":"%s"}\n' "$$s"; \
		$(SIM_ENGINE) --app $(SIM_LIB) $(SIM_SETTINGS) "$$s" || rc=$$?; \
	done; exit $$rc

sim-build: $(SIM_LIB)
	@$(MAKE) --no-print-directory -C $(SIM_DIR)/engine $(if $(SIM_SAN),san,cli)

$(SIM_AUTOCONF): $(APP_SRC)/prj.conf $(APP_SRC)/Kconfig
	$(need-conf)
	@$(MAKE) --no-print-directory build
	@touch $@

$(SIM_STACK):
	@$(MAKE) --no-print-directory -C $(ONRP_ROOT)/firmware/stack build-test/plain/onrp_conf.h

# The app's settings without those the stack's header has, and without the
# stack's own build options (CONFIG_ONRP_MAC_*, _NET_*, _PHY_*): the
# simulator's. Some size the node's structures (the cell's children,
# CONFIG_ONRP_MAC_CHILD_MAX): the app's copy must have the engine's.
$(SIM_CONF): $(SIM_AUTOCONF) $(SIM_STACK)
	@mkdir -p $(dir $@)
	@sed -n 's/^#define \(CONFIG_[A-Za-z0-9_]*\).*/\1/p' $(SIM_STACK) > $@.stack
	@grep -v -w -F -f $@.stack $(SIM_AUTOCONF) | grep -v -E '^#define CONFIG_ONRP_(MAC|NET|PHY)_' > $@
	@rm -f $@.stack

$(SIM_LIB): $(SIM_APP_SRC) $(SIM_APP_HDR) $(SIM_LIB_SRC) $(SIM_LIB_HDR) $(SIM_CONF) $(SIM_STACK) \
	   $(SIM_DIR)/app/app.mk
	@mkdir -p $(dir $@)
	$(CC) $(SIM_CFLAGS) $(SIM_LDFLAGS) -o $@ $(SIM_APP_SRC) $(SIM_LIB_SRC)

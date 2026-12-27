# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ stack — PC unit tests (ztest on native_sim, run by twister)
# and the plain-C check of the portable code; SAN=1 runs the tests with
# the address and undefined-behaviour sanitizers (../sanitize.mk). The
# stack itself is built by the firmwares that use it (node,
# gateway/radio). `make help` lists the targets.

-include .makelocal
# The tools come from the setup folder (`make setup`, setup/sdk.mk); its
# Python has twister's dependencies.
include ../../setup/sdk.mk

PYTHON3_DIR := $(dir $(PYTHON3))
TWISTER     := PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" $(PYTHON3) $(ZEPHYR_BASE)/scripts/twister

# One suite directory per area under tests/; TESTS=tests/mac runs one.
TESTS    ?= tests
# Twister's own folder in it is emptied by every `make test`; beside it
# stay the settings header and the random-input builds.
TEST_OUT ?= build-test
include ../sanitize.mk

# The portable code: PHY port helpers, MAC codec, configuration and core,
# MAC security with the portable AES (not the nrf_oberon backend), DLC /
# CVG codecs and the data service, CDD and the update, simulator. Compiled with the host compiler and no Zephyr include path,
# so a Zephyr (or Nordic) header there fails the build (doc/architecture.org,
# "Dependencies only point down").
PLAIN_SRC := $(filter-out src/mac/config/cfg_pb.c, \
               $(wildcard src/phy/*.c src/mac/pdu/*.c src/mac/config/*.c src/mac/core/*.c \
                          src/dlc/*.c src/cvg/*.c src/net/*.c src/cdd/*.c src/ota/*.c \
                          src/node/*.c sim/src/*.c)) \
             $(filter-out src/mac/sec/aes_oberon.c,$(wildcard src/mac/sec/*.c))
HOST_CC   ?= cc
PLAIN_FLAGS := -std=c11 -Wall -Wextra -Wno-unused-parameter -Werror -Iinclude -Isim/include

.PHONY: help setup test plain-check test-clean fuzz fuzz-build fuzz-seeds fuzz-cover

help:
	@echo "make setup                          the tools, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make test        [TESTS=tests/mac]  plain-C check, then the unit tests on native_sim"
	@echo "                 [SAN=1]            ... with the sanitizers (address, leaks,"
	@echo "                                    undefined behaviour): a report fails the"
	@echo "                                    test; takes about three times as long"
	@echo "make plain-check                    compile the portable code without Zephyr"
	@echo "make fuzz [FUZZ=<name>] [FUZZ_SECONDS=60]"
	@echo "                                    robustness tests with random input (needs clang):"
	@echo "                                    every target, or the one named, over its inputs in"
	@echo "                                    tests/fuzz/corpus and FUZZ_SECONDS of new ones;"
	@echo "                                    FUZZ_SECONDS=0: the kept inputs only"
	@echo "make fuzz-cover [FUZZ=<name>]       the lines of the stack those inputs reach"
	@echo "make fuzz-seeds                     write the first inputs of every target again"
	@echo "make test-clean                     remove $(TEST_OUT)/"

# The settings' defaults (Kconfig.conf) and the data service's
# buffers (Kconfig.net) as a header: Zephyr builds get them from
# Kconfig.
PLAIN_CONF := $(TEST_OUT)/plain/onrp_conf.h

setup:
	$(ONRP_SETUP) ncs zephyr-sdk

$(PLAIN_CONF): Kconfig.conf Kconfig.net scripts/plain.Kconfig scripts/conf_header.py
	$(call onrp-need,ncs)
	@mkdir -p $(dir $@)
	@$(PYTHON3) scripts/conf_header.py $(ZEPHYR_BASE)/scripts/kconfig scripts/plain.Kconfig $@

plain-check: $(PLAIN_CONF)
	@for f in $(PLAIN_SRC); do \
		$(HOST_CC) $(PLAIN_FLAGS) -DCONFIG_ONRP_NODE_ROUTING=1 -include $(PLAIN_CONF) \
			-c -o /dev/null $$f || exit 1; \
	done
	@for f in src/node/*.c; do \
		$(HOST_CC) $(PLAIN_FLAGS) -include $(PLAIN_CONF) -c -o /dev/null $$f || exit 1; \
	done
	@echo "plain C: $(words $(PLAIN_SRC)) files, no Zephyr headers"

test: plain-check
	$(call onrp-need,ncs zephyr-sdk)
	$(SAN_ENV) $(TWISTER) -T $(TESTS) -p native_sim --outdir $(TEST_OUT)/unit --clobber-output \
		--inline-logs --no-detailed-test-id -v $(SAN_TWISTER) || $(call san-fail,$(TEST_OUT))

# Robustness tests with random input: tests/fuzz/fuzz.mk, tests/fuzz/README.org.
include tests/fuzz/fuzz.mk

test-clean:
	rm -rf $(TEST_OUT)
